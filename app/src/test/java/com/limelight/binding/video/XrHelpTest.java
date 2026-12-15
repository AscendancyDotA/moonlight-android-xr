package com.limelight.binding.video;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.HashSet;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

import org.junit.Test;

public class XrHelpTest {

    private static Set<String> names(String dir) throws Exception {
        File f = new File("src/main/res/" + dir + "/xr_help.xml");
        if (!f.exists()) {
            f = new File("app/src/main/res/" + dir + "/xr_help.xml");
        }
        String xml = new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8);
        Set<String> out = new HashSet<>();
        Matcher m = Pattern.compile("<string name=\"([a-z0-9_]+)\">([^<]*)</string>").matcher(xml);
        while (m.find()) {
            // Every text is a title line, then the text
            assertTrue(m.group(1), m.group(2).contains("\\n"));
            out.add(m.group(1));
        }
        return out;
    }

    private static int rows(int face) {
        switch (face) {
            case XrShared.COG_TAB_SCREEN: return XrShared.COG_SLIDER_AIM_DEADZONE + 1;
            case XrShared.COG_TAB_DISPLAY: return XrShared.COG_DISPLAY_SLIDER_ROW + 1;
            case XrShared.COG_TAB_3D: return XrShared.COG_ROW3D_COUNT;
            case XrShared.COG_TAB_PICTURE: return XrShared.PICTURE_VALUES;
            default: return XrShared.COG_ROOM_ROW_COUNT;
        }
    }

    @Test
    public void everyRowAndButtonHasItsHelpInEnglishAndGerman() throws Exception {
        Set<String> en = names("values");
        Set<String> de = names("values-de");
        assertEquals(en, de);
        int[] faces = { XrShared.COG_TAB_SCREEN, XrShared.COG_TAB_DISPLAY, XrShared.COG_TAB_3D,
                        XrShared.COG_TAB_PICTURE, XrHelp.FACE_ROOM };
        for (int face : faces) {
            for (int row = 0; row < rows(face); row++) {
                String key = XrHelp.key(face * XrShared.HELP_FACE_STRIDE + row);
                assertTrue(key, en.contains(key));
            }
            String button = XrHelp.key(face * XrShared.HELP_FACE_STRIDE + XrShared.HELP_ROW_BUTTON);
            assertTrue(face + " " + button, en.contains(button));
        }
        // The Diorama tab's pages: the page switch, every value, A/B and reset
        for (int page = 0; page < XrShared.COG_DIO_PAGES; page++) {
            int face = page == 0 ? XrShared.COG_TAB_DIORAMA : XrHelp.FACE_ROOM + page;
            assertEquals(page, XrHelp.dioPage(face));
            int base = face * XrShared.HELP_FACE_STRIDE;
            assertTrue(en.contains(XrHelp.key(base + XrShared.COG_DIO_ROW_PAGE)));
            int n = page == XrShared.TUNE_PAGE_PRESETS ? XrShared.COG_PRESET_ROWS - 1
                    : Tune.pageRows(page);
            for (int row = 1; row <= n; row++) {
                String key = XrHelp.key(base + row);
                assertNotNull(page + "/" + row, key);
                assertTrue(key, en.contains(key));
            }
            assertTrue(en.contains(XrHelp.key(base + XrShared.HELP_ROW_BUTTON)));
            assertTrue(en.contains(XrHelp.key(base + XrShared.HELP_ROW_BUTTON + 1)));
        }
        assertNull(XrHelp.key(-1));
    }

    @Test
    public void aTitleLineThenTheText() {
        XrHelp.Text t = XrHelp.split("Grid\nMesh vertices across.");
        assertEquals("Grid", t.title);
        assertEquals("Mesh vertices across.", t.body);
        assertEquals("", XrHelp.split("Only a title").body);
    }

    // Round 9 test 2: the debug build is minified, and R8 stripped every
    // R.string.xr_help_ field (only reflection named them), so no help was
    // ever found on the headset while this test passed on the desktop. The
    // lookup goes through Resources.getIdentifier now; the keep rule stays
    // for the reflection fallback.
    @Test
    public void helpStringsSurviveMinification() throws Exception {
        File f = new File("proguard-rules.pro");
        if (!f.exists()) {
            f = new File("app/proguard-rules.pro");
        }
        String rules = new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8);
        assertTrue(rules.contains("com.limelight.R$string"));
        assertTrue(rules.contains("xr_help_*"));
        File src = new File("src/main/java/com/limelight/binding/video/XrHelp.java");
        if (!src.exists()) {
            src = new File("app/" + src.getPath());
        }
        String java = new String(Files.readAllBytes(src.toPath()), StandardCharsets.UTF_8);
        assertTrue(java.contains("getIdentifier(key, \"string\""));
        assertTrue(java.contains("resId(context, key(id))"));
    }
}
