// Round 15: the depth model's OpenCL context at low GPU priority.
//
// LiteRT's GPU delegate runs the depth model through OpenCL and makes its
// context itself, with no option for how its work is scheduled against the
// rest of the GPU's. Qualcomm's cl_qcom_priority_hint is the context property
// for that: work in a context at low priority gives way to the GPU's other
// work, here the frame loop's.
//
// The delegate opens "libOpenCL.so" by name and takes every OpenCL function
// from it by name. A library of that name in the app's own directory is found
// ahead of the system's, so this is one: it opens the system's by its path
// and hands every call on to it untouched (cl_forward.S, a jump through a
// table), all but clCreateContext, which adds the hint where the device has
// the extension and falls back to the plain call where the hinted one is
// refused. Built for arm64 only; elsewhere the delegate finds the system's
// library as before.
//
// MOONLIGHT_CL_PRIORITY in the environment says what to ask for ("low",
// "normal", "high", anything else for nothing); the property
// debug.moonlight.clpriority (1 nothing, 2 low, 3 normal, 4 high) goes over
// it. What came of it is left in MOONLIGHT_CL_PRIORITY_GOT for the stats.
#include <dlfcn.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/system_properties.h>
#include <android/log.h>

#include "cl_names.h"

#define TAG "xr-cl"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, TAG, __VA_ARGS__)

#define EXPORT __attribute__((visibility("default")))

typedef int32_t cl_int;
typedef uint32_t cl_uint;
typedef intptr_t cl_context_properties;
typedef void* cl_context;
typedef void* cl_device_id;

#define CL_SUCCESS 0
#define CL_INVALID_OPERATION (-59)
#define CL_DEVICE_EXTENSIONS 0x1030
// cl_qcom_priority_hint (cl_ext_qcom.h)
#define CL_CONTEXT_PRIORITY_HINT_QCOM 0x40C9
#define CL_PRIORITY_HINT_HIGH_QCOM 0x40CA
#define CL_PRIORITY_HINT_NORMAL_QCOM 0x40CB
#define CL_PRIORITY_HINT_LOW_QCOM 0x40CC

#define PROP_CL_PRIORITY "debug.moonlight.clpriority"
#define ENV_ASK "MOONLIGHT_CL_PRIORITY"
#define ENV_GOT "MOONLIGHT_CL_PRIORITY_GOT"
#define MAX_PROPS 32

typedef cl_context (*CreateContextFn)(const cl_context_properties*, cl_uint, const cl_device_id*,
                                      void*, void*, cl_int*);
typedef cl_int (*GetDeviceInfoFn)(cl_device_id, cl_uint, size_t, void*, size_t*);

// The system library's functions, in CL_FORWARD_NAMES' order; cl_forward.S
// jumps through it
__attribute__((visibility("hidden"))) void* cl_real[CL_FORWARD_COUNT];

// A function the system's library does not have: an error for the ones that
// answer with a code, nothing for the ones that answer with an object
static cl_int missingCode(void) {
    return CL_INVALID_OPERATION;
}

static void* missingObject(void) {
    return NULL;
}

static int answersWithObject(const char* name) {
    return strncmp(name, "clCreate", 8) == 0 || strncmp(name, "clEnqueueMap", 12) == 0
            || strncmp(name, "clNew", 5) == 0 || strncmp(name, "clImport", 8) == 0
            || strncmp(name, "clGetExtensionFunctionAddress", 29) == 0;
}

__attribute__((constructor)) static void loadSystemLibrary(void) {
    // By path: by name it would be this library again
    static const char* const PATHS[] = {
        "/vendor/lib64/libOpenCL.so", "/system/vendor/lib64/libOpenCL.so",
        "/system/lib64/libOpenCL.so", "/vendor/lib64/libOpenCL-pixel.so",
        "/vendor/lib64/libOpenCL-car.so", "/vendor/lib64/egl/libGLES_mali.so",
        "/system/vendor/lib64/egl/libGLES_mali.so", "/vendor/lib64/libPVROCL.so",
    };
    void* lib = NULL;
    const char* from = "";
    for (size_t i = 0; i < sizeof(PATHS) / sizeof(PATHS[0]) && lib == NULL; i++) {
        lib = dlopen(PATHS[i], RTLD_NOW | RTLD_LOCAL);
        from = PATHS[i];
    }
    int found = 0;
    for (int i = 0; i < CL_FORWARD_COUNT; i++) {
        void* fn = lib != NULL ? dlsym(lib, CL_FORWARD_NAMES[i]) : NULL;
        found += fn != NULL;
        cl_real[i] = fn != NULL ? fn
                : answersWithObject(CL_FORWARD_NAMES[i]) ? (void*)missingObject
                : (void*)missingCode;
    }
    if (lib == NULL) {
        LOGW("no system OpenCL library to hand on to (%s), the depth model will not find OpenCL",
             dlerror());
    }
    else {
        LOGI("handing OpenCL on to %s, %d of %d functions", from, found, CL_FORWARD_COUNT);
    }
}

// The hint to ask for, 0 for none
static cl_context_properties wantedHint(const char** name) {
    const char* ask = getenv(ENV_ASK);
    char prop[PROP_VALUE_MAX] = "";
    if (__system_property_get(PROP_CL_PRIORITY, prop) > 0 && prop[0] >= '1' && prop[0] <= '4') {
        static const char* const FORCED[] = { "", "low", "normal", "high" };
        ask = FORCED[prop[0] - '1'];
    }
    if (ask != NULL && strcmp(ask, "low") == 0) {
        *name = "low";
        return CL_PRIORITY_HINT_LOW_QCOM;
    }
    if (ask != NULL && strcmp(ask, "normal") == 0) {
        *name = "normal";
        return CL_PRIORITY_HINT_NORMAL_QCOM;
    }
    if (ask != NULL && strcmp(ask, "high") == 0) {
        *name = "high";
        return CL_PRIORITY_HINT_HIGH_QCOM;
    }
    *name = "default";
    return 0;
}

static int deviceHasHint(cl_device_id device) {
    GetDeviceInfoFn info = (GetDeviceInfoFn)cl_real[CL_INDEX_clGetDeviceInfo];
    if (device == NULL) {
        return 0;
    }
    size_t size = 0;
    if (info(device, CL_DEVICE_EXTENSIONS, 0, NULL, &size) != CL_SUCCESS || size == 0
            || size > 65536) {
        return 0;
    }
    char* ext = malloc(size + 1);
    if (ext == NULL) {
        return 0;
    }
    int has = 0;
    if (info(device, CL_DEVICE_EXTENSIONS, size, ext, NULL) == CL_SUCCESS) {
        ext[size] = '\0';
        has = strstr(ext, "cl_qcom_priority_hint") != NULL;
    }
    free(ext);
    return has;
}

EXPORT cl_context clCreateContext(const cl_context_properties* props, cl_uint count,
                                  const cl_device_id* devices, void* notify, void* user,
                                  cl_int* err) {
    CreateContextFn real = (CreateContextFn)cl_real[CL_INDEX_clCreateContext];
    const char* name = "default";
    cl_context_properties hint = wantedHint(&name);
    if (hint == 0) {
        setenv(ENV_GOT, "default (not asked)", 1);
    }
    else if (count < 1 || devices == NULL || !deviceHasHint(devices[0])) {
        setenv(ENV_GOT, "default (no cl_qcom_priority_hint)", 1);
        LOGI("OpenCL context: %s priority asked for, the device has no cl_qcom_priority_hint", name);
    }
    else {
        // The caller's properties with the hint at the end, any hint of its
        // own left out
        cl_context_properties with[MAX_PROPS + 3];
        int n = 0;
        int fits = 1;
        for (const cl_context_properties* p = props; p != NULL && p[0] != 0; p += 2) {
            if (p[0] == CL_CONTEXT_PRIORITY_HINT_QCOM) {
                continue;
            }
            if (n + 2 > MAX_PROPS) {
                fits = 0;
                break;
            }
            with[n++] = p[0];
            with[n++] = p[1];
        }
        if (fits) {
            with[n++] = CL_CONTEXT_PRIORITY_HINT_QCOM;
            with[n++] = hint;
            with[n] = 0;
            cl_int e = CL_SUCCESS;
            cl_context made = real(with, count, devices, notify, user, &e);
            if (made != NULL && e == CL_SUCCESS) {
                if (err != NULL) {
                    *err = e;
                }
                setenv(ENV_GOT, name, 1);
                LOGI("OpenCL context at %s priority (cl_qcom_priority_hint)", name);
                return made;
            }
            LOGW("OpenCL context at %s priority refused (%d), made without the hint", name, e);
        }
        setenv(ENV_GOT, "default (hint refused)", 1);
    }
    return real(props, count, devices, notify, user, err);
}
