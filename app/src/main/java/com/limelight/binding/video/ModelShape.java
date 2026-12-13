package com.limelight.binding.video;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * Sets the input size a TFLite flatbuffer is built at, in the bytes, before
 * an interpreter is made from it. The resizable ZipDepth export keeps no size
 * in any of its operators, only in the shapes its tensors were written with,
 * and the interpreter works every shape out again from the input's when it
 * prepares the graph, before the GPU delegate takes it. So an export written
 * at one size runs at another once its input tensor says so, and the delegate
 * compiles straight for that size rather than for the written one first.
 *
 * A tensor's shape is a flatbuffer vector: its length, then its dims, all
 * little endian int32. Every 1 x H x W x 3 of the written size is set,
 * which is the input and the few elementwise tensors right behind it that
 * share its shape; their shapes are worked out again anyway.
 */
public final class ModelShape {

    private ModelShape() {
    }

    /**
     * Rewrites every [4, 1, fromH, fromW, 3] int32 run in model to
     * [4, 1, toH, toW, 3], in place, and says how many there were. The
     * buffer has to be writable; its position is left alone.
     */
    public static int setInputSize(ByteBuffer model, int fromH, int fromW, int toH, int toW) {
        ByteBuffer b = model.duplicate().order(ByteOrder.LITTLE_ENDIAN);
        int[] want = { 4, 1, fromH, fromW, 3 };
        int found = 0;
        int end = b.limit() - want.length * 4;
        // Flatbuffer vectors are 4 byte aligned
        for (int at = 0; at <= end; at += 4) {
            boolean match = true;
            for (int i = 0; i < want.length; i++) {
                if (b.getInt(at + i * 4) != want[i]) {
                    match = false;
                    break;
                }
            }
            if (match) {
                b.putInt(at + 8, toH);
                b.putInt(at + 12, toW);
                found++;
                at += want.length * 4 - 4;
            }
        }
        return found;
    }
}
