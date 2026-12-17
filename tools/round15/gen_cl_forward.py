"""Round 15: writes cl-priority's forwarding stubs.

  gen_cl_forward.py <names.txt> <out dir>

names.txt: one OpenCL function a line, the ones LiteRT's GPU delegate looks
up by name (the strings `cl[A-Z]...` of libtensorflowlite_gpu_jni.so) that the
headset's own libOpenCL.so has. Out come cl_forward.S (a jump through a table
for each, arm64) and cl_names.h (the names in the table's order).
clCreateContext is left to cl_priority.c, which wraps it.
"""
import sys, os

names = [l.strip() for l in open(sys.argv[1]) if l.strip()]
names = sorted(set(names))
assert "clCreateContext" in names and "clGetDeviceInfo" in names
out = sys.argv[2]
with open(os.path.join(out, "cl_names.h"), "w", newline="\n") as f:
    f.write("// Written by tools/round15/gen_cl_forward.py: the OpenCL functions handed on, in\n"
            "// the order of the table cl_forward.S jumps through\n")
    f.write("#define CL_FORWARD_COUNT %d\n" % len(names))
    for i, n in enumerate(names):
        if n in ("clCreateContext", "clGetDeviceInfo"):
            f.write("#define CL_INDEX_%s %d\n" % (n, i))
    f.write("static const char* const CL_FORWARD_NAMES[CL_FORWARD_COUNT] = {\n")
    for n in names:
        f.write("    \"%s\",\n" % n)
    f.write("};\n")
with open(os.path.join(out, "cl_forward.S"), "w", newline="\n") as f:
    f.write("// Written by tools/round15/gen_cl_forward.py: each OpenCL function LiteRT asks this\n"
            "// library for, as a jump to the system library's own through cl_real (x16 is\n"
            "// the scratch register a call may spoil, so every argument goes through as it\n"
            "// came). clCreateContext is in cl_priority.c.\n"
            "#if defined(__aarch64__)\n"
            "    .text\n"
            "    .macro FWD name, index\n"
            "    .globl \\name\n"
            "    .type \\name, %function\n"
            "    .p2align 2\n"
            "\\name:\n"
            "    adrp x16, cl_real\n"
            "    add x16, x16, :lo12:cl_real\n"
            "    ldr x16, [x16, #(\\index * 8)]\n"
            "    br x16\n"
            "    .size \\name, . - \\name\n"
            "    .endm\n\n")
    for i, n in enumerate(names):
        if n != "clCreateContext":
            f.write("    FWD %s, %d\n" % (n, i))
    f.write("#endif\n")
print(len(names), "names")
