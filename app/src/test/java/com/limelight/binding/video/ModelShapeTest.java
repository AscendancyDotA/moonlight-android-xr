package com.limelight.binding.video;

import org.junit.Test;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

import static org.junit.Assert.assertEquals;

/** The input size written into a flatbuffer's tensor shapes, and nothing else. */
public class ModelShapeTest {

    private static ByteBuffer ints(int... values) {
        ByteBuffer b = ByteBuffer.allocate(values.length * 4).order(ByteOrder.LITTLE_ENDIAN);
        for (int v : values) {
            b.putInt(v);
        }
        b.clear();
        return b;
    }

    @Test
    public void everyInputShapedVectorIsSet() {
        ByteBuffer b = ints(7, 4, 1, 384, 384, 3, 9, 4, 1, 384, 384, 3, 4, 1, 384, 384, 1);
        assertEquals(2, ModelShape.setInputSize(b, 384, 384, 288, 512));
        ByteBuffer le = b.duplicate().order(ByteOrder.LITTLE_ENDIAN);
        assertEquals(288, le.getInt(3 * 4));
        assertEquals(512, le.getInt(4 * 4));
        assertEquals(288, le.getInt(9 * 4));
        assertEquals(512, le.getInt(10 * 4));
        // A one channel tensor of the same size is not the input's shape
        assertEquals(384, le.getInt(14 * 4));
        assertEquals(384, le.getInt(15 * 4));
        assertEquals(0, b.position());
    }

    @Test
    public void unalignedRunsAndOtherSizesAreLeftAlone() {
        ByteBuffer b = ByteBuffer.allocate(64).order(ByteOrder.LITTLE_ENDIAN);
        b.position(2);
        b.putInt(4).putInt(1).putInt(384).putInt(384).putInt(3);
        b.clear();
        assertEquals(0, ModelShape.setInputSize(b, 384, 384, 288, 512));
        assertEquals(0, ModelShape.setInputSize(ints(4, 1, 288, 512, 3), 384, 384, 288, 512));
        // Set twice: from the size it was set to
        ByteBuffer c = ints(4, 1, 384, 384, 3);
        assertEquals(1, ModelShape.setInputSize(c, 384, 384, 288, 512));
        assertEquals(1, ModelShape.setInputSize(c, 288, 512, 384, 672));
        assertEquals(384, c.duplicate().order(ByteOrder.LITTLE_ENDIAN).getInt(8));
        assertEquals(672, c.duplicate().order(ByteOrder.LITTLE_ENDIAN).getInt(12));
    }

    @Test
    public void anyRunIsRewrittenWholeAndOthersAreLeft() {
        ByteBuffer b = ints(16, 1, 5, 11, 49152, 4, 1, 5, 11, 49152, 4, 1, 5, 11, 7);
        assertEquals(1, ModelShape.rewriteRuns(b, new int[] { 4, 1, 5, 11, 49152 },
                new int[] { 4, 1, 4, 7, 49152 }));
        ByteBuffer le = b.duplicate().order(ByteOrder.LITTLE_ENDIAN);
        assertEquals(5, le.getInt(2 * 4));
        assertEquals(4, le.getInt(7 * 4));
        assertEquals(7, le.getInt(8 * 4));
        assertEquals(5, le.getInt(12 * 4));
        // Four channels for the inpaint network's input
        ByteBuffer c = ints(4, 1, 320, 704, 4, 4, 1, 320, 704, 3);
        assertEquals(1, ModelShape.setInputSize(c, 320, 704, 256, 448, 4));
        assertEquals(448, c.duplicate().order(ByteOrder.LITTLE_ENDIAN).getInt(12));
        assertEquals(704, c.duplicate().order(ByteOrder.LITTLE_ENDIAN).getInt(32));
    }
}
