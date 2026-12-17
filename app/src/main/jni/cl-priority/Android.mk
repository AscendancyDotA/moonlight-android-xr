LOCAL_PATH := $(call my-dir)

# The depth model's OpenCL context at low GPU priority (see cl_priority.c).
# The name is the system library's on purpose, and only arm64 has the jumps.
ifeq ($(TARGET_ARCH_ABI),arm64-v8a)

include $(CLEAR_VARS)

LOCAL_MODULE := OpenCL
LOCAL_SRC_FILES := cl_priority.c cl_forward.S
LOCAL_CFLAGS := -Wall -Werror -fvisibility=hidden -O2
LOCAL_LDLIBS := -ldl -llog

include $(BUILD_SHARED_LIBRARY)

endif
