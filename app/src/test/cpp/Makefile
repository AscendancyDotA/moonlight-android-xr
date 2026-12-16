# Builds and runs the tests for the renderer modules that have no GL, OpenXR
# or Android in them, with whatever C compiler the machine has.
#
#     make -C app/src/test/cpp test

CC ?= cc
CFLAGS ?= -std=gnu11 -Wall -Werror -O1 -g
SRC := ../../main/jni/xr-renderer
AUDIO := ../../main/jni/xr-audio
INCLUDES := -Istubs -I$(SRC)
OUT := build

TESTS := $(OUT)/test_math $(OUT)/test_depthmap $(OUT)/test_atlas $(OUT)/test_roommesh \
         $(OUT)/test_layout $(OUT)/test_audio $(OUT)/test_rate $(OUT)/test_gate \
         $(OUT)/test_pinch $(OUT)/test_notice $(OUT)/test_glow $(OUT)/test_grade \
         $(OUT)/test_keys $(OUT)/test_controller $(OUT)/test_headaim $(OUT)/test_gamepad \
         $(OUT)/test_crop $(OUT)/test_boundary $(OUT)/test_stagecost $(OUT)/test_kbplace \
         $(OUT)/test_netfill $(OUT)/test_diorama $(OUT)/test_depthrange \
         $(OUT)/test_steady $(OUT)/test_panelplace $(OUT)/test_layerbudget $(OUT)/test_uiplace \
         $(OUT)/test_recall

.PHONY: test clean

test: $(TESTS)
	@for t in $(TESTS); do ./$$t || exit 1; done

$(OUT)/test_math: test_math.c check.h $(SRC)/xr_math.c $(SRC)/xr_math.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_math.c $(SRC)/xr_math.c -lm

$(OUT)/test_depthmap: test_depthmap.c check.h $(SRC)/xr_depthmap.c $(SRC)/xr_depthmap.h $(SRC)/xr_shared.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_depthmap.c $(SRC)/xr_depthmap.c -lm

# Reads the atlases that ship as well, relative to this directory
$(OUT)/test_atlas: test_atlas.c check.h $(SRC)/xr_atlas.c $(SRC)/xr_atlas.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_atlas.c $(SRC)/xr_atlas.c -lm

# Reads the room meshes that ship as well, relative to this directory
$(OUT)/test_roommesh: test_roommesh.c check.h $(SRC)/xr_roommesh.c $(SRC)/xr_roommesh.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_roommesh.c $(SRC)/xr_roommesh.c -lm

# The hover zones, the stand in, the Room tab's lanes and the 3D tab's track
# and presets, with the screen maths the stand in is hit tested through
$(OUT)/test_layout: test_layout.c check.h $(SRC)/xr_layout.c $(SRC)/xr_layout.h $(SRC)/xr_tune.c $(SRC)/xr_math.c \
                    $(SRC)/xr_math.h $(SRC)/xr_shared.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_layout.c $(SRC)/xr_layout.c $(SRC)/xr_math.c $(SRC)/xr_tune.c -lm

# The display refresh rate choice, the frame budget that steps it down, and
# the depth rate governor and capture gate spent before it
$(OUT)/test_rate: test_rate.c check.h $(SRC)/xr_rate.c $(SRC)/xr_rate.h $(SRC)/xr_shared.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_rate.c $(SRC)/xr_rate.c -lm

# Who may point, the controllers' own clocks and the gaze bridge
$(OUT)/test_gate: test_gate.c check.h $(SRC)/xr_gate.c $(SRC)/xr_gate.h $(SRC)/xr_math.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_gate.c $(SRC)/xr_gate.c -lm

# Where a hand's pinch comes from and when it presses, the triple pinch that
# locks the hands, and the drag the eyes start
$(OUT)/test_pinch: test_pinch.c check.h $(SRC)/xr_pinch.c $(SRC)/xr_pinch.h $(SRC)/xr_math.c \
                   $(SRC)/xr_math.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_pinch.c $(SRC)/xr_pinch.c $(SRC)/xr_math.c -lm

# The panels' fades and the splash's timing
$(OUT)/test_notice: test_notice.c check.h $(SRC)/xr_notice.c $(SRC)/xr_notice.h $(SRC)/xr_shared.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_notice.c $(SRC)/xr_notice.c -lm

# The glow's steady luma, its roll off along a dark edge and the edge pass
# built from them
$(OUT)/test_glow: test_glow.c check.h $(SRC)/xr_glow.c $(SRC)/xr_glow.h $(SRC)/xr_math.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_glow.c $(SRC)/xr_glow.c -lm

# The picture grade: its lanes, the identity at the ticks, the clamp and a
# pixel worked by hand
$(OUT)/test_grade: test_grade.c check.h $(SRC)/xr_grade.c $(SRC)/xr_grade.h $(SRC)/xr_shared.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_grade.c $(SRC)/xr_grade.c -lm

# The keyboard's states, its lit and locked modifiers, key repeat and size
$(OUT)/test_keys: test_keys.c check.h $(SRC)/xr_keys.c $(SRC)/xr_keys.h $(SRC)/xr_shared.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_keys.c $(SRC)/xr_keys.c -lm

# When the ray's beam is drawn, when a controller's model is, and where the
# model goes
$(OUT)/test_controller: test_controller.c check.h $(SRC)/xr_controller.c $(SRC)/xr_controller.h \
                        $(SRC)/xr_math.c $(SRC)/xr_math.h $(SRC)/xr_gate.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_controller.c $(SRC)/xr_controller.c $(SRC)/xr_math.c -lm

# The head turning the mouse, the frames it drops, and the controller's
# pointer moving the mouse by how far its point moves
$(OUT)/test_headaim: test_headaim.c check.h $(SRC)/xr_headaim.c $(SRC)/xr_headaim.h $(SRC)/xr_shared.h \
                     $(SRC)/xr_math.c $(SRC)/xr_math.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_headaim.c $(SRC)/xr_headaim.c $(SRC)/xr_math.c -lm

# The controllers as one pad: the mapping, the dead zones, what is held back
# and the switch between the pad and the pointer
$(OUT)/test_gamepad: test_gamepad.c check.h $(SRC)/xr_gamepad.c $(SRC)/xr_gamepad.h $(SRC)/xr_shared.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_gamepad.c $(SRC)/xr_gamepad.c -lm

# The picture crop: its limits, the texture matrix, the screen's shape and the
# pointer mapped back onto the frame
$(OUT)/test_crop: test_crop.c check.h $(SRC)/xr_crop.c $(SRC)/xr_crop.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_crop.c $(SRC)/xr_crop.c -lm

# When the guardian's boundary is asked hidden or shown, and a refusal retried
# The keyboard's placement: tethered, free, grabbed and resized
$(OUT)/test_kbplace: test_kbplace.c check.h $(SRC)/xr_kbplace.c $(SRC)/xr_kbplace.h $(SRC)/xr_math.c \
                     $(SRC)/xr_math.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_kbplace.c $(SRC)/xr_kbplace.c $(SRC)/xr_math.c -lm

$(OUT)/test_boundary: test_boundary.c check.h $(SRC)/xr_boundary.c $(SRC)/xr_boundary.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_boundary.c $(SRC)/xr_boundary.c -lm

# The depth stage thread's per map CPU work at each detail step, checked and
# timed, built at -O2 the way the app builds it
$(OUT)/test_stagecost: test_stagecost.c check.h $(SRC)/xr_depthmap.c $(SRC)/xr_depthmap.h \
                       $(SRC)/xr_shared.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -O2 $(INCLUDES) -o $@ test_stagecost.c $(SRC)/xr_depthmap.c -lm

# The audio module ships at -O2 and this test prints what its kernels cost, so
# it is built the way the app builds it
$(OUT)/test_audio: test_audio.c check.h $(AUDIO)/xr_audio.c $(AUDIO)/xr_audio.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -O2 $(INCLUDES) -I$(AUDIO) -o $@ test_audio.c $(AUDIO)/xr_audio.c -lm

clean:
	rm -rf $(OUT)

# The inpaint network's padding, packing, unpacking and freshness
$(OUT)/test_netfill: test_netfill.c check.h $(SRC)/xr_netfill.c $(SRC)/xr_netfill.h $(SRC)/xr_shared.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_netfill.c $(SRC)/xr_netfill.c -lm

# The diorama's grid, depth curve, cut, placement and what its mesh costs to
# build at every grid size
$(OUT)/test_diorama: test_diorama.c check.h $(SRC)/xr_diorama.c $(SRC)/xr_diorama.h $(SRC)/xr_shared.h $(SRC)/xr_tune.c $(SRC)/xr_tune.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -O2 $(INCLUDES) -o $@ test_diorama.c $(SRC)/xr_diorama.c $(SRC)/xr_tune.c -lm

# Round 8's depth range modes, iw3's foreground curves and the Range page
$(OUT)/test_depthrange: test_depthrange.c check.h $(SRC)/xr_depthrange.c $(SRC)/xr_depthrange.h \
                        $(SRC)/xr_rangenet.h $(SRC)/xr_shared.h $(SRC)/xr_tune.c $(SRC)/xr_tune.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -O2 $(INCLUDES) -o $@ test_depthrange.c $(SRC)/xr_depthrange.c $(SRC)/xr_tune.c -lm

# Round 9: the per texel steady filter, the cut hold, the mesh ramp and the
# range lock
$(OUT)/test_steady: test_steady.c check.h $(SRC)/xr_steady.c $(SRC)/xr_steady.h $(SRC)/xr_shared.h \
                    $(SRC)/xr_tune.c $(SRC)/xr_tune.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -O2 $(INCLUDES) -o $@ test_steady.c $(SRC)/xr_steady.c $(SRC)/xr_tune.c -lm

# Round 9: where the settings panel and the stats hang, tethered or free
$(OUT)/test_panelplace: test_panelplace.c check.h $(SRC)/xr_panelplace.c $(SRC)/xr_panelplace.h \
                        $(SRC)/xr_kbplace.c $(SRC)/xr_kbplace.h $(SRC)/xr_math.c $(SRC)/xr_math.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_panelplace.c $(SRC)/xr_panelplace.c $(SRC)/xr_kbplace.c \
	    $(SRC)/xr_math.c -lm

# Round 9 test 2: the order layers go in over the runtime's limit, and the
# count a frame with the settings panel, the keyboard and the stats all up
# comes to with the help sheet kept
$(OUT)/test_layerbudget: test_layerbudget.c check.h $(SRC)/xr_layerbudget.c $(SRC)/xr_layerbudget.h \
                         $(SRC)/xr_shared.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_layerbudget.c $(SRC)/xr_layerbudget.c -lm

# Round 11: the near copy of the picture the pointer lands on and the bar's
# frame over the hand
$(OUT)/test_uiplace: test_uiplace.c check.h $(SRC)/xr_uiplace.c $(SRC)/xr_uiplace.h $(SRC)/xr_math.c \
                     $(SRC)/xr_math.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_uiplace.c $(SRC)/xr_uiplace.c $(SRC)/xr_math.c -lm

# Round 11 test 3: the menu button's short and long press, the picture
# fetched back in view and the default places everything comes back to
$(OUT)/test_recall: test_recall.c check.h $(SRC)/xr_recall.c $(SRC)/xr_recall.h \
                    $(SRC)/xr_panelplace.c $(SRC)/xr_panelplace.h $(SRC)/xr_kbplace.c \
                    $(SRC)/xr_math.c $(SRC)/xr_math.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_recall.c $(SRC)/xr_recall.c $(SRC)/xr_panelplace.c \
	    $(SRC)/xr_kbplace.c $(SRC)/xr_math.c -lm
