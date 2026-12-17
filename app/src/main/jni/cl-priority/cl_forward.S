// Written by tools/round15/gen_cl_forward.py: each OpenCL function LiteRT asks this
// library for, as a jump to the system library's own through cl_real (x16 is
// the scratch register a call may spoil, so every argument goes through as it
// came). clCreateContext is in cl_priority.c.
#if defined(__aarch64__)
    .text
    .macro FWD name, index
    .globl \name
    .type \name, %function
    .p2align 2
\name:
    adrp x16, cl_real
    add x16, x16, :lo12:cl_real
    ldr x16, [x16, #(\index * 8)]
    br x16
    .size \name, . - \name
    .endm

    FWD clBuildProgram, 0
    FWD clCompileProgram, 1
    FWD clCreateBuffer, 2
    FWD clCreateCommandQueue, 3
    FWD clCreateCommandQueueWithProperties, 4
    FWD clCreateContextFromType, 6
    FWD clCreateEventFromEGLSyncKHR, 7
    FWD clCreateFromEGLImageKHR, 8
    FWD clCreateFromGLBuffer, 9
    FWD clCreateFromGLTexture, 10
    FWD clCreateImage, 11
    FWD clCreateImage2D, 12
    FWD clCreateImage3D, 13
    FWD clCreateKernel, 14
    FWD clCreateKernelsInProgram, 15
    FWD clCreatePipe, 16
    FWD clCreateProgramWithBinary, 17
    FWD clCreateProgramWithBuiltInKernels, 18
    FWD clCreateProgramWithSource, 19
    FWD clCreateSampler, 20
    FWD clCreateSamplerWithProperties, 21
    FWD clCreateSemaphoreWithPropertiesKHR, 22
    FWD clCreateSubBuffer, 23
    FWD clCreateSubDevices, 24
    FWD clCreateUserEvent, 25
    FWD clEnqueueAcquireEGLObjectsKHR, 26
    FWD clEnqueueAcquireGLObjects, 27
    FWD clEnqueueBarrier, 28
    FWD clEnqueueBarrierWithWaitList, 29
    FWD clEnqueueCopyBuffer, 30
    FWD clEnqueueCopyBufferRect, 31
    FWD clEnqueueCopyBufferToImage, 32
    FWD clEnqueueCopyImage, 33
    FWD clEnqueueCopyImageToBuffer, 34
    FWD clEnqueueFillBuffer, 35
    FWD clEnqueueFillImage, 36
    FWD clEnqueueMapBuffer, 37
    FWD clEnqueueMapImage, 38
    FWD clEnqueueMarker, 39
    FWD clEnqueueMarkerWithWaitList, 40
    FWD clEnqueueMigrateMemObjects, 41
    FWD clEnqueueNDRangeKernel, 42
    FWD clEnqueueNativeKernel, 43
    FWD clEnqueueReadBuffer, 44
    FWD clEnqueueReadBufferRect, 45
    FWD clEnqueueReadImage, 46
    FWD clEnqueueReleaseEGLObjectsKHR, 47
    FWD clEnqueueReleaseGLObjects, 48
    FWD clEnqueueSVMFree, 49
    FWD clEnqueueSVMMap, 50
    FWD clEnqueueSVMMemFill, 51
    FWD clEnqueueSVMMemcpy, 52
    FWD clEnqueueSVMUnmap, 53
    FWD clEnqueueSignalSemaphoresKHR, 54
    FWD clEnqueueTask, 55
    FWD clEnqueueUnmapMemObject, 56
    FWD clEnqueueWaitForEvents, 57
    FWD clEnqueueWaitSemaphoresKHR, 58
    FWD clEnqueueWriteBuffer, 59
    FWD clEnqueueWriteBufferRect, 60
    FWD clEnqueueWriteImage, 61
    FWD clFinish, 62
    FWD clFlush, 63
    FWD clGetCommandQueueInfo, 64
    FWD clGetContextInfo, 65
    FWD clGetDeviceIDs, 66
    FWD clGetDeviceInfo, 67
    FWD clGetEventInfo, 68
    FWD clGetEventProfilingInfo, 69
    FWD clGetExtensionFunctionAddress, 70
    FWD clGetExtensionFunctionAddressForPlatform, 71
    FWD clGetImageInfo, 72
    FWD clGetKernelArgInfo, 73
    FWD clGetKernelInfo, 74
    FWD clGetKernelWorkGroupInfo, 75
    FWD clGetMemObjectInfo, 76
    FWD clGetPipeInfo, 77
    FWD clGetPlatformIDs, 78
    FWD clGetPlatformInfo, 79
    FWD clGetProgramBuildInfo, 80
    FWD clGetProgramInfo, 81
    FWD clGetSamplerInfo, 82
    FWD clGetSupportedImageFormats, 83
    FWD clLinkProgram, 84
    FWD clReleaseCommandQueue, 85
    FWD clReleaseContext, 86
    FWD clReleaseDevice, 87
    FWD clReleaseEvent, 88
    FWD clReleaseKernel, 89
    FWD clReleaseMemObject, 90
    FWD clReleaseProgram, 91
    FWD clReleaseSampler, 92
    FWD clRetainCommandQueue, 93
    FWD clRetainContext, 94
    FWD clRetainDevice, 95
    FWD clRetainEvent, 96
    FWD clRetainKernel, 97
    FWD clRetainMemObject, 98
    FWD clRetainProgram, 99
    FWD clRetainSampler, 100
    FWD clSVMAlloc, 101
    FWD clSVMFree, 102
    FWD clSetEventCallback, 103
    FWD clSetKernelArg, 104
    FWD clSetKernelArgSVMPointer, 105
    FWD clSetKernelExecInfo, 106
    FWD clSetMemObjectDestructorCallback, 107
    FWD clSetUserEventStatus, 108
    FWD clUnloadCompiler, 109
    FWD clUnloadPlatformCompiler, 110
    FWD clWaitForEvents, 111
#endif
