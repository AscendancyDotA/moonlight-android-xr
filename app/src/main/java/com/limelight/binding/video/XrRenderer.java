package com.limelight.binding.video;

import android.app.Activity;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.SurfaceTexture;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Process;
import android.preference.PreferenceManager;
import android.text.TextUtils;
import android.view.Surface;

import com.limelight.FileLog;
import com.limelight.LimeLog;
import com.limelight.R;
import com.limelight.binding.input.EyeTrackingPermission;
import com.limelight.binding.input.VrKeyLayout;
import com.limelight.binding.input.XrPad;
import com.limelight.preferences.PreferenceConfiguration;
import com.limelight.preferences.XrDisplayRates;
import com.limelight.utils.BugReport;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Date;
import java.util.Locale;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicLong;
import java.util.concurrent.atomic.AtomicReference;

import static com.limelight.binding.video.XrShared.*;

/**
 * Presents the decoded stream in an OpenXR session. Same input contract as
 * GlPassthroughRenderer: the decoder renders into our SurfaceTexture, and we
 * consume it from the frame loop thread. All OpenXR work happens in native
 * code, this class owns the thread and the SurfaceTexture plumbing.
 */
public class XrRenderer implements SurfaceTexture.OnFrameAvailableListener {

    static {
        System.loadLibrary("xr-renderer");
    }

    // Averaged over this many inferences before hitting logcat
    private static final int DEPTH_STATS_INTERVAL = 30;
    // Far longer than any gap between two maps of a running stream, so a gap
    // this long is a stall or the headset off the head, and stays out of the
    // period
    private static final long DEPTH_PERIOD_GAP_NS = 1000000000L;
    private static final int DEPTH_AGE_INTERVAL = 300;


    // Written by the frame loop thread and read by whichever thread reports the
    // stats, so the write has to be visible across them
    private volatile long nativeCtx;
    // Held around every native call made off the frame loop, and by the frame
    // loop while it frees the context, so no thread can reach a context that
    // is halfway through being destroyed
    private final Object nativeLock = new Object();
    private Thread renderThread;
    private Thread depthThread;
    private Thread depthStageThread;
    private SurfaceTexture surfaceTexture;
    private Surface inputSurface;
    // The frame loop reads the SurfaceTexture every frame, so it cannot be
    // released out from under it. If cleanup arrives while the loop is still
    // running it leaves a note instead, and the loop releases both on its way
    // out.
    private final Object teardownLock = new Object();
    private boolean renderThreadDone;
    private boolean releaseOnExit;

    private final AtomicInteger pendingFrames = new AtomicInteger(0);
    // Every frame the producer has queued since the start, never reset, for a
    // source that has no decoder stats of its own to read its rate off
    private final AtomicLong framesArrived = new AtomicLong();
    private final float[] texMatrix = new float[16];
    private volatile boolean stopping;
    // Set once the session has been focused, which is when a launch is through
    private volatile boolean focusedOnce;
    // The session gone to stopping or idle after that, as the listener was
    // last told. Frame loop only.
    private boolean sessionAway;
    private long videoFrameIndex;

    // The depth pipeline. Each capture travels in one of DEPTH_PAIRS pairs of
    // native staging: the frame loop reads it back, the stage thread turns it
    // into model input, the depth thread runs the model, and the stage thread
    // uploads the map (DepthPairs). With two pairs the next frame is read
    // back while the model runs and the last map goes up while the next one
    // runs, so the model is the only stage a map waits on. The frame loop
    // never waits: with no pair free, or a capture already waiting, it skips
    // the frame, so depth runs at whatever rate the model manages. All of it
    // under depthLock, which only the two depth threads ever wait on.
    private final Object depthLock = new Object();
    private final DepthPairs pairs = new DepthPairs(DEPTH_PAIRS);
    // What each stage of a pair's trip cost, when the stage thread started on
    // it, and the frame it came from, each written by the thread doing that
    // stage before it hands the pair on under the lock
    private final long[] pairCaptureNs = new long[DEPTH_PAIRS];
    private final long[] pairFinishNs = new long[DEPTH_PAIRS];
    private final long[] pairStartNs = new long[DEPTH_PAIRS];
    private final long[] pairInferenceNs = new long[DEPTH_PAIRS];
    private final long[] pairFrameIndex = new long[DEPTH_PAIRS];
    private final long[] pairFrameNs = new long[DEPTH_PAIRS];
    private boolean depthExit;
    private int skippedFrames;
    private volatile boolean depthReady;
    // The size each pair was captured at, set by the frame loop before the
    // pair is handed on under the lock like the rest
    private final DepthSize[] pairSize = new DepthSize[DEPTH_PAIRS];

    // ZipDepth's detail, as the short side of its input. The choice is Auto
    // or a short side, from the settings or the 3D tab; the side running is
    // what captures are taken at, in the picture's own shape (DepthInput),
    // which the depth thread follows by resizing the model. Auto is the
    // governor's to move between its steps, judged every DETAIL_WINDOW_NS on
    // the maps the stage thread counts. Only a session whose model resizes
    // (ZipDepth on a Gen 2 headset) has any of this; the rest stay on their
    // route's one size.
    private static final long DETAIL_WINDOW_NS = 2000000000L;
    private boolean detailSteps;
    private volatile int detailChoice = DepthDetail.AUTO;
    private volatile int detailRunning = DepthDetail.side(DepthDetail.AUTO_START);
    private DepthDetailGovernor detailGovernor;
    // The input captures were last taken at, frame loop only, which the
    // next keeps when the picture's shape has only moved a little
    private DepthSize captureSize;
    // The depth model while it runs, for the frame loop to ask for sizes
    private volatile MidasDepthSource depthModel;
    // The crop's shape held back until it has stayed a while
    private final ShapeHold shapeHold = new ShapeHold();
    // A size the pool would not build, said once
    private DepthSize shapeFailedSaid;
    // What the model runs at now and what moving there took, for the overlay,
    // and what to warn about the side running, null for nothing
    private volatile DepthSize modelSize;
    private volatile String modelRuntime;
    private volatile long modelSwitchMs = -1;
    private volatile String sideWarning;
    // The largest short side that has made its proving maps here
    private volatile int stableSide;
    // The edge work's settings this session: hole fill, merge, dilation and
    // the inpaint layer's short side and rate
    private volatile int holeFill;
    private boolean holeMerge;
    private int edgeDilation;
    private int inpaintShort;
    private int inpaintRate;
    // iw3's inpainting network (HOLE_FILL_NET): its thread, started the first
    // time the fill is chosen in a session with the depth model, its short
    // side and rate, live from the 3D tab, and what it last did
    private Thread netThread;
    private volatile boolean netExit;
    private volatile int netShort = InpaintNet.SHORT_DEFAULT;
    private volatile float netRate = InpaintNet.RATE_DEPTH;
    // The network's sizes while its thread runs, for the overlay's cache line
    private volatile InpaintNetSource netSource;
    // A padded size building in the background, waited out before the next capture
    private DepthSize netBuilding;
    private volatile DepthSize netSize;
    private volatile String netRuntime;
    private volatile float netRunMs;
    private volatile float netPairsPerSecond;
    private volatile String netWarning;
    // Short sides the network ended the app on, the one on trial and its
    // runs, and the largest that has run here; see InpaintNetGuard
    private final java.util.Set<Integer> netBroken =
            java.util.Collections.synchronizedSet(new java.util.TreeSet<Integer>());
    private final java.util.Set<Integer> netProven = new java.util.HashSet<>();
    private volatile int netStable;
    private int netTrialSide = -1;
    private int netTrialRuns;
    // The rate row: Auto hands the rate to its governor, judged on windows
    // of its own
    private volatile boolean rateAuto;
    private DepthRateGovernor rateGovernor;
    private long rateWindowNs;
    private long rateMapsSeen;
    private long rateInferenceSeen;
    // Short sides that ended the app before, and the side on trial on the
    // depth thread, with its maps so far; see DepthDetailGuard
    private final java.util.Set<Integer> detailBroken =
            java.util.Collections.synchronizedSet(new java.util.TreeSet<Integer>());
    private final java.util.Set<Integer> detailProven = new java.util.HashSet<>();
    private int trialSide = -1;
    private int trialMaps;
    private volatile Context guardContext;
    // A short side the model would not load, for the frame loop to take out
    // of the governor's range, -1 for none
    private volatile int detailDropped = -1;
    private long detailWindowNs;
    private long detailMapsSeen;
    private long detailInferenceSeen;
    // Counted by the stage thread for every map made, and the model's time
    // spent on them, at the step running when it was made
    private final java.util.concurrent.atomic.AtomicLong mapsMade =
            new java.util.concurrent.atomic.AtomicLong();
    private final java.util.concurrent.atomic.AtomicLong mapsInferenceNs =
            new java.util.concurrent.atomic.AtomicLong();

    // What of the stream is picture. Frame loop only, apart from the crop
    // read for the pointer, which is a fresh array each change.
    private static final long BARS_EVERY_NS = 2000000000L;
    private int cropMode = XrCrop.OFF;
    private int[] cropCustom;
    private volatile float[] cropNow = XrCrop.none();
    private BlackBarDetector barDetector;
    private ByteBuffer barsBuffer;
    private long barsLastNs;
    private int cropVideoW;
    private int cropVideoH;
    private final float[] pointerOnFrame = new float[2];

    // How far behind the picture the depth map is. The map warping a frame was
    // computed from an earlier one, and then reused until the next inference
    // lands, so during camera motion it is spatially offset from the colour it
    // is warping. Measured rather than assumed: these are the frame index and
    // clock reading of the frame the live depth map came from.
    private volatile long publishedFrameIndex;
    private volatile long publishedFrameNs;

    // Stats overlay. Text is drawn to a bitmap on whichever thread reports the
    // stats, then handed to the frame loop, which owns the GL context. Two
    // buffers so the drawing side never writes one the renderer is reading.
    private final AtomicReference<ByteBuffer> pendingOverlay = new AtomicReference<>();
    private ByteBuffer[] overlayBuffers;
    private int overlayBufferIndex;
    private Bitmap overlayBitmap;
    private Canvas overlayCanvas;
    private Paint overlayPaint;
    // The glyph advance over the text size of the overlay's monospace face
    private float overlayAdvance;
    // The part of the texture the last stats took, written before the buffer
    // is handed over and read after it is taken
    private volatile int overlayUsedW;
    private volatile int overlayUsedH;
    private volatile float lastInferenceMs;
    // Which model, at what size, on which runtime, for the overlay
    private volatile String depthLabel = "";
    private volatile float lastDepthAgeMs;
    private volatile int lastDepthSkips;
    // Maps a second as the last Depth stage line measured them
    private volatile float lastMapsPerSecond;
    // Whether the 3D is on, as the frame before said. The bar and the 3D tab
    // can switch it off for the rest of the session, and while it is off the
    // model is not fed, so it sits idle until it comes back on.
    private volatile boolean stereoLive = true;
    // The eye tracking permission is not refused, or not the platform's to
    // grant. Look to point only works with it.
    private volatile boolean gazeAllowed = true;
    // Where the start stopped, if it did
    private volatile XrStartFailure startFailure;

    // Controller pointer. The native side does the ray maths and hands back a
    // hit point and a button mask, this side turns that into host events. The
    // slots in that array and the ids the panel reports are the IN_ and
    // SETTING_ values in XrShared, so both sides read them off the same file.
    private final float[] inputState = new float[IN_SLOTS];
    private int heldButtons;
    // Gamepad mode's pad as the listener was last told it: plugged in or not,
    // then its buttons, triggers and sticks in the IN_PAD_ order. Frame loop
    // only.
    private boolean padPlugged;
    private final int[] padSent = new int[IN_PAD_RY - IN_PAD_BUTTONS + 1];
    // The host's rumble on that pad as the last word said it, written from
    // the connection's thread, and the word last handed down, frame loop only
    private final Object rumbleLock = new Object();
    private long rumbleCount;
    private volatile long rumbleWord;
    private long rumbleHanded;
    // The head's yaw against the screen, for the virtual surround. Written by
    // the frame loop and read by the audio thread once a block.
    private volatile float headYaw;
    private InputListener inputListener;
    private volatile SessionListener sessionListener;
    private Context prefsContext;
    private PreferenceConfiguration prefConfig;

    // The baked rooms that ship with the app, a mesh and its atlases each,
    // named by the picker cell that shows them in roomMeshFile and
    // roomAtlasFiles below
    private static final String ROOM_DIR = "rooms";
    // The controller drawn at each hand when the setting is on, baked the way
    // the rooms are and painted from its vertex colours
    private static final String CONTROLLER_MODEL = "models/controller.room";

    // Panel art on its way to the GPU. XrPanels draws it on the loader thread
    // and it waits here for the frame loop, which owns the GL context. The
    // splash is the exception, drawn before the frame loop starts so it is
    // up from the first frame.
    private final AtomicReference<ByteBuffer> pendingSplash = new AtomicReference<>();
    private final AtomicReference<ByteBuffer[]> pendingKbSheets = new AtomicReference<>();
    private final AtomicReference<ByteBuffer> pendingKbButton = new AtomicReference<>();
    // Built next to the art and read on the frame loop when it uploads
    private volatile float[][] kbKeyRects;
    private volatile int[][] kbCodes;
    private volatile int[] kbCropW;
    private volatile int kbStartState = -1;
    // The modifiers each keyboard sheet was last drawn with lit and locked,
    // those the host has been told are held, and the state last saved. Frame
    // loop only, and the sheets are only drawn again once the first set is up.
    private final int[] kbSheetMods = new int[KB_STATE_COUNT];
    private final int[] kbSheetLocks = new int[KB_STATE_COUNT];
    private boolean kbArtUp;
    private int heldKbMods;
    private int kbStateSaved = -1;
    // Where the keyboard's layout and numpad are kept between sessions, as its
    // KB_ state
    static final String KB_STATE_PREF = "vr_keyboard_state";
    // One sheet at a time is drawn again off the frame loop, and waits here
    private final AtomicReference<KbSheet> pendingKbSheet = new AtomicReference<>();
    private boolean kbSheetDrawing;

    // The report sheet: what its fields hold, which opening of it is up, and
    // what was last drawn and handed down, all frame loop only. It is drawn
    // again on a thread of its own whenever what it shows changes, one
    // drawing at a time, and goes up from the frame loop once done if it is
    // still for the opening that is up.
    private final XrReportForm reportForm = new XrReportForm();
    private volatile XrPanels.ReportSheet reportArt;
    private int reportOpening;
    private String reportDrawn;
    private boolean reportDrawing;
    private boolean reportSendHanded;
    private final AtomicReference<ReportDrawing> pendingReport = new AtomicReference<>();

    private final AtomicReference<ByteBuffer> pendingExitButton = new AtomicReference<>();
    private final AtomicReference<ByteBuffer> pendingExitPlain = new AtomicReference<>();
    private final AtomicReference<ByteBuffer> pendingExitHot = new AtomicReference<>();
    private final AtomicReference<ByteBuffer> pendingCancelHot = new AtomicReference<>();

    private final AtomicReference<ByteBuffer> pendingPickerArt = new AtomicReference<>();
    private final AtomicReference<ByteBuffer> pendingEnvButton = new AtomicReference<>();
    // Every sheet of the settings panel, in COG_ART_ order
    private final AtomicReference<ByteBuffer[]> pendingCogSheets = new AtomicReference<>();
    private final AtomicReference<ByteBuffer> pendingCogButton = new AtomicReference<>();
    // The values beside the Room or Picture tab's tracks, drawn on the frame
    // loop when the frame says one has moved, and the values last drawn
    private XrPanels.Readout cogReadout;
    private XrPanels.TuneStrip cogTune;
    // Round 11: the built in set in force for the Presets page's Active line
    // (TunePresets.active), the values' hash it was worked out for, and the
    // one the strip shows
    private int activePreset = -1;
    private int activePresetHash;
    private int activePresetDrawn = -1;
    // Round 9: the help sheet and the row it was last drawn for
    private XrHelp.Sheet helpSheet;
    private int helpDrawnId = -1;
    // Round 9 test 2: the first sheet drawn and the first id without a text,
    // each said once a session
    private boolean helpDrawnSaid;
    private boolean helpMissingSaid;
    private long clocksLoggedMs;
    private final int[] readoutDrawn = new int[READOUT_VALUES];
    private final int[] readoutWanted = new int[READOUT_VALUES];
    // The toast's sheet, drawn on the frame loop when a notice goes up, and
    // the words of the notices this side raises, each a line and the one
    // under it: queued from any thread, then kept in slots the native side
    // names them by
    private XrPanels.Toast toast;
    // The marks on the display tab's cells, drawn on the frame loop when one
    // moves, and the cells they were last drawn for
    private XrPanels.Marks cogMarks;
    // The time and the battery, for the first line of the stats and the strip
    // over the settings panel, and what the strip last said
    private volatile XrClock clock;
    private XrPanels.ClockStrip cogClock;
    private String cogClockDrawn;
    private final int[] marksDrawn = new int[MARK_VALUES];
    private final int[] marksWanted = new int[MARK_VALUES];
    // The tick a press on the panels makes, built once off the frame loop and
    // fed from it, whether one is on its way, and whether the session is over,
    // which a late one is let go for. Handed over under the lock.
    private final Object clickLock = new Object();
    private volatile XrClickSound clickSound;
    private boolean clickSoundStarting;
    private boolean clickSessionOver;
    private final ConcurrentLinkedQueue<NoticeWords> pendingNotices = new ConcurrentLinkedQueue<>();
    private final NoticeWords[] noticeTexts = new NoticeWords[TOAST_TEXT_SLOTS];
    private int noticeSlot;
    // The hand lock hint's sheet, only drawn in a session that may show it
    private final AtomicReference<ByteBuffer> pendingHandHint = new AtomicReference<>();
    // The Ko-fi sheet the About tab opens, in every session
    private final AtomicReference<ByteBuffer> pendingKofi = new AtomicReference<>();
    // The 3D switch's two faces, only drawn in a session with stereo to switch
    private final AtomicReference<ByteBuffer> pendingStereoOff = new AtomicReference<>();
    private final AtomicReference<ByteBuffer> pendingStereoOn = new AtomicReference<>();
    private final AtomicReference<ByteBuffer> pendingDioButton = new AtomicReference<>();
    // The ray's switch's two faces, drawn in every session
    private final AtomicReference<ByteBuffer> pendingRayOff = new AtomicReference<>();
    private final AtomicReference<ByteBuffer> pendingRayOn = new AtomicReference<>();
    // Head aim's switch's two faces, the same
    private final AtomicReference<ByteBuffer> pendingAimOff = new AtomicReference<>();
    private final AtomicReference<ByteBuffer> pendingAimOn = new AtomicReference<>();
    // And gamepad mode's, pointer and gamepad
    private final AtomicReference<ByteBuffer> pendingPadOff = new AtomicReference<>();
    private final AtomicReference<ByteBuffer> pendingPadOn = new AtomicReference<>();
    // A baked room on its way to the GPU, read off the frame loop like the art
    // above. The native side shows the void in its place until it has landed.
    // The mesh, the atlases and the cell they belong to travel as one, so a
    // room picked while another is being read can never leave the native side
    // with half of each.
    private static final class RoomAssets {
        final int cell;
        final ByteBuffer mesh;
        final int meshBytes;
        // Whole .atlas files, which go up as they were read, in the slot order
        // the mesh's parts name them by
        final ByteBuffer[] atlases;

        RoomAssets(int cell, ByteBuffer mesh, ByteBuffer[] atlases) {
            this.cell = cell;
            this.mesh = mesh;
            this.meshBytes = mesh.remaining();
            this.atlases = atlases;
        }
    }

    private final AtomicReference<RoomAssets> pendingRoom = new AtomicReference<>();
    // The controller model, read once a session off the frame loop, small
    // enough to read whether or not it is shown so the Display tab's row can
    // bring it up at once
    private final AtomicReference<ByteBuffer> pendingControllerModel = new AtomicReference<>();
    // Only the room on screen is resident. Every pick takes a new ticket, so a
    // room still being read for an earlier pick is never parked over the one
    // chosen since, and the cell last parked is not read again while it stands.
    // Both only under roomLock, which is what makes the check and the park one
    // step against a pick.
    private final Object roomLock = new Object();
    private int roomTicket;
    private int parkedRoomCell = -1;
    private XrPanels panels;
    private volatile int environmentChoice = ENV_CELL_VOID;
    private volatile boolean passthroughOn;

    /**
     * Pointer events out of the VR session. Called on the frame loop thread.
     * Buttons are 0 left, 1 right, 2 middle.
     */
    public interface InputListener {
        void onVrPointerMove(float u, float v);
        // Relative mouse motion in host pixels, right and down positive: the
        // head's turn while head aim is on, with the pointer's nudges added,
        // since in that mode nothing moves the mouse to a position
        void onVrMouseMove(int dx, int dy);
        void onVrButton(int button, boolean down);
        void onVrScroll(int clicks);
        // Gamepad mode's pad, the two controllers as one Xbox pad: plugged in
        // or out on the host, then each time it changes what it reads, PAD_
        // button bits, triggers 0 to 255 and sticks -32766 to 32766, up
        // positive. Always plugged in before its first state and let go of
        // before it comes out.
        void onVrGamepadPlugged(boolean plugged);
        void onVrGamepadState(int buttons, int leftTrigger, int rightTrigger,
                              int leftX, int leftY, int rightX, int rightY);
        // A key from the in world keyboard: a virtual key code over
        // KB_CODE_VK, the key at that place on a US keyboard. The modifiers,
        // KB_MOD_ bits, are the ones held down on the host while it goes.
        void onVrKey(int code, int modifiers);
        // The modifiers lit on the keyboard now, KB_MOD_ bits, which are to
        // be held down on the host until they go out
        void onVrModifiers(int modifiers);
        // The exit prompt was confirmed, so the session is to end
        void onVrExit();
    }

    public void setInputListener(InputListener listener) {
        this.inputListener = listener;
    }

    // Told when the runtime ends the session under the stream
    public void setSessionListener(SessionListener listener) {
        this.sessionListener = listener;
    }

    /**
     * Whether the eyes may point, which they may not while the eye tracking
     * permission is refused. Read fresh each frame, so an answer that arrives
     * mid session takes effect on the next. Any thread.
     */
    public void setGazeAllowed(boolean allowed) {
        gazeAllowed = allowed;
    }

    /**
     * How far the head has turned from the screen, in radians, positive to
     * the left, as of the last frame. 0 with the screen locked to the head.
     * Any thread.
     */
    public float getHeadYaw() {
        return headYaw;
    }

    /**
     * The host's rumble for gamepad mode's pad, the two motors as they came:
     * the low one on the left controller, the high one on the right, until
     * the host says otherwise or the pad comes out. Any thread; the frame
     * loop picks it up.
     */
    public void setRumble(short lowFreqMotor, short highFreqMotor) {
        synchronized (rumbleLock) {
            rumbleCount++;
            rumbleWord = XrPad.rumbleWord(rumbleCount, lowFreqMotor, highFreqMotor);
        }
    }

    /**
     * Whether the session has been focused yet. Until it has, the runtime may
     * still be holding the launch, behind a boundary prompt for one, and the
     * activity can be stopped meanwhile without the user having left. Any
     * thread.
     */
    public boolean hasBeenFocused() {
        return focusedOnce;
    }

    /**
     * Says something on the toast inside the session, where a 2d toast or
     * dialog is never seen: a line, and a quieter one under it or null. Any
     * thread; it goes up once the frame loop next comes round.
     */
    public void showNotice(String text, String more) {
        showNotice(text, more, false);
    }

    // The same, where the second line is a path: cut from the middle when it
    // will not fit, so the folder it starts in and the file both stay in view
    private void showNotice(String text, String more, boolean path) {
        if (text != null) {
            pendingNotices.add(new NoticeWords(text, more, path));
        }
    }

    // A notice of this side's own, as it waits for its turn
    private static final class NoticeWords {
        final String text;
        final String more;
        final boolean path;

        NoticeWords(String text, String more, boolean path) {
            this.text = text;
            this.more = more;
            this.path = path;
        }
    }

    /**
     * Told when a VR session could not be started at all, so the activity can
     * do something visible about it rather than stream into a window the
     * headset's shell never shows. Called off the main thread.
     */
    public interface SessionListener {
        // failure says where the start stopped, never null
        void onVrUnavailable(XrStartFailure failure);

        // The runtime ended a running session (quit from the system menu, the
        // session lost, a frame call failing), so nothing will show the
        // stream again. Once at most, from the render thread, and never for
        // a stop the activity asked for. reason is for the log.
        void onVrSessionEnded(String reason);

        // After the first focus the session went to stopping or idle, which
        // is what a removed headset does, and later came back to focused.
        // Once each way, in turn, from the render thread.
        default void onVrSessionAway() {
        }

        default void onVrSessionBack() {
        }
    }

    // How long a start is waited for before it counts as failed
    private static final int INIT_WAIT_SECONDS = 5;

    // The page the Ko-fi sheet's code points at, which the sheet writes out
    // beside it as well
    static final String SUPPORT_URL = "https://ko-fi.com/moonlightxr";

    private static native void nativeSetFileLog(String path, int level);
    // Where the last start that failed stopped, as XrStartFailure reads it, or
    // null. Taken once.
    private static native String[] nativeTakeStartFailure();
    // envResTier is the EnvResTier the room renders at: 0 low, 1 standard,
    // 2 high, 3 ultra. fps is the stream's, which the display rate is matched to.
    private native long nativeInit(Activity activity, int width, int height, int fps,
                                   int stereoMode, int depthWidth, int depthHeight,
                                   boolean depthDebug, int convergence, int depthScale,
                                   boolean handTracking, int sharpenMode, int supersampleMode,
                                   boolean perfOverlay,
                                   boolean ambilight, int ambiLevel, boolean roomLight,
                                   int envResTier);
    private native void nativeSetCaptureDir(long ctx, String dir);
    // Round 13: how the frame loop and the depth model share the GPU
    // (GPU_PRIORITY_), before nativeInit; and the low priority context each
    // depth model size's thread runs in (0 when there is none)
    private static native void nativeSetGpuPriority(int mode);
    // Round 16: the display rate picked in the 2d settings (0 automatic) and
    // whether the diorama draws a picture for every refresh, before nativeInit
    private static native void nativeSetDisplayPrefs(int displayHz, boolean dioEveryRefresh);
    private native long nativeBindModelGl(long ctx);
    private native void nativeUnbindModelGl(long gl);
    private native int nativeGetTexId(long ctx);
    private native ByteBuffer nativeGetModelInput(long ctx, int pair);
    private native ByteBuffer nativeGetModelOutput(long ctx, int pair);
    private native ByteBuffer nativeGetModelSummary(long ctx, int pair);
    private native long nativeCaptureDepthInput(long ctx, float[] texMatrix, int pair, int mapW,
                                                int mapH);
    private native void nativeSetBoundaryHide(long ctx, boolean hide);
    private native boolean nativeSampleBars(long ctx, float[] texMatrix, ByteBuffer dst);
    private native void nativeSetCrop(long ctx, float left, float top, float right, float bottom);
    private native void nativeSetDetailAndCrop(long ctx, int detail, boolean detailLive,
                                               int cropMode);
    private native void nativeRestoreDepthRate(long ctx);
    private native long nativeFinishDepthCapture(long ctx, int pair);
    private native long nativeUploadDepth(long ctx, int pair);
    private native void nativeDropDepth(long ctx, int pair);
    private native boolean nativeBindDepthContext(long ctx);
    private native void nativeUnbindDepthContext(long ctx);
    private native boolean nativeBindDepthStageContext(long ctx);
    private native void nativeUnbindDepthStageContext(long ctx);
    private native int nativeWaitBeginFrame(long ctx);
    private native void nativeEndFrame(long ctx, boolean newFrame, float[] texMatrix,
                                       float distance, float quadWidth, float curvature,
                                       boolean headLocked, float separation, boolean eyeSwap,
                                       boolean passthrough);
    private native void nativeUpdateInput(long ctx, float distance, float quadWidth,
                                          float curvature, boolean headLocked,
                                          boolean pointerEnabled, boolean gazeEnabled,
                                          boolean pointerSleep, float[] out);
    private native void nativeSetScreenPose(long ctx, float[] pose);
    // The keyboard's placement as a session left it, KB_PLACE_VALUES floats
    private native void nativeSetKbPlace(long ctx, float[] place);
    // The room's assets name the picker cell they belong to, which the native
    // side turns into its own room style
    private native void nativeUploadRoomModel(long ctx, ByteBuffer mesh, int length, int cell);
    private native void nativeUploadRoomAtlas(long ctx, ByteBuffer atlas, int cell, int slot);
    // The controller model's .room file, whole
    private native void nativeUploadControllerModel(long ctx, ByteBuffer mesh, int length);
    // Whether the controller model is drawn, which the Display tab's row
    // then writes back
    private native void nativeSetControllerModel(long ctx, boolean on);
    private native void nativeUploadPicker(long ctx, ByteBuffer grid, ByteBuffer button, int cells);
    private native void nativeUploadCog(long ctx, ByteBuffer[] sheets, ByteBuffer button);
    private native void nativeUploadCogReadout(long ctx, ByteBuffer strip, int[] values);
    // One room's own Room tab values, by the picker cell that shows it
    private native void nativeSetRoomLevels(long ctx, int cell, int brightness, boolean glow,
                                            int light, int screen);
    // The running model's own separation and convergence, in the preferences'
    // units, which the 3D tab's reset goes back to, and the separations its
    // presets write, in cell order
    private native void nativeSetDepthDefaults(long ctx, int separation, int convergence,
                                               int[] presets);
    // Brightness, contrast, gamma and saturation over the picture, in the
    // PICTURE_ order and units
    private native void nativeSetPicture(long ctx, int[] picture);
    // The sheets, key rectangles, code tables and the widths shown in
    // KB_STATE_ order, and the state to start in, or -1 to keep the one up
    private native void nativeUploadKeyboard(long ctx, ByteBuffer[] sheets, ByteBuffer buttonIcon,
                                             float[][] keyRects, int[][] codes, int[] cropW,
                                             int startState);
    private native void nativeUploadKeyboardSheet(long ctx, int state, ByteBuffer sheet);
    private native void nativeUploadReport(long ctx, ByteBuffer sheet);
    private native void nativeSetReportSend(long ctx, boolean ready);
    private native void nativeUploadExit(long ctx, ByteBuffer button, ByteBuffer promptPlain,
                                         ByteBuffer promptExitHot, ByteBuffer promptCancelHot);
    private native boolean nativeGetCylinderSupported(long ctx);
    private native boolean nativeHasBeenFocused(long ctx);
    // A PRESENCE_ value, for a removed headset's hold
    private native int nativeGetPresence(long ctx);
    // Why the runtime ended the frame loop, or null
    private native String nativeGetExitReason(long ctx);
    private native String nativeGetRuntime(long ctx);
    private native void nativeUploadHandHint(long ctx, ByteBuffer sheet);
    private native void nativeUploadKofi(long ctx, ByteBuffer sheet);
    // Whether this session may show the hand lock hint, before the first frame
    private native void nativeSetHandHint(long ctx, boolean wanted);
    private native void nativeUploadStereoButton(long ctx, ByteBuffer off, ByteBuffer on);
    private native void nativeUploadRayButton(long ctx, ByteBuffer off, ByteBuffer on);
    private native void nativeUploadAimButton(long ctx, ByteBuffer off, ByteBuffer on);
    private native void nativeUploadPadButton(long ctx, ByteBuffer off, ByteBuffer on);
    private native void nativeUploadSplash(long ctx, ByteBuffer sheet);
    // The toast's words for a notice just gone up, and a notice of this
    // side's own to be queued, a TOAST_TEXT under its slot
    private native void nativeUploadToast(long ctx, ByteBuffer sheet, int kind, int arg);
    private native void nativePushNotice(long ctx, int kind, int arg);
    private native void nativeUploadCogMarks(long ctx, ByteBuffer strip);
    private native void nativeUploadCogClock(long ctx, ByteBuffer strip);
    // Whether a press ticks, which the display tab's row reads back
    private native void nativeSetClickSound(long ctx, boolean on);
    // Whether a session starts with the ray drawn, which the bar's ray button
    // and the Display tab's row then switch for the session
    private native void nativeSetShowRay(long ctx, boolean on);
    // Whether a session starts with head aim on, its pixels a degree and its
    // dead zone in degrees a second
    private native void nativeSetHeadAim(long ctx, boolean on, int sensitivity, int deadZone);
    // Whether a session starts in gamepad mode, and the sticks' dead zone in
    // the whole percent the settings keep for a real pad
    private native void nativeSetGamepad(long ctx, int shortcut, int deadzonePercent);
    // The host's rumble on the pad, each motor 0 to 65535
    private native void nativeSetRumble(long ctx, int lowMotor, int highMotor);
    // The depth model will make no map this session, so the splash stops
    // waiting for one. Any thread.
    private native void nativeDepthGaveUp(long ctx);
    private native void nativeSetEnvironment(long ctx, int choice);
    private native void nativeUploadOverlay(long ctx, ByteBuffer pixels, int width, int height,
                                            int usedW, int usedH);
    private native float nativeGetWarpGpuMs(long ctx);
    // The rate the display is on, and the one the session last asked for, 0
    // when it has not asked
    private native float nativeGetDisplayRate(long ctx);
    private native float nativeGetAskedRate(long ctx);
    // The depth maps a second the model runs at: fixed, never cut, or on Auto
    // the most the governor starts at and cuts from when the budget is missed
    private native void nativeSetDepthRate(long ctx, float perSecond, boolean fixed);
    // The diorama's mode and values, at the start and whenever one moves
    // The Diorama tab's values, TUNE_ order, at the start and whenever Java
    // moves one (the 3D tab's view steps)
    private native void nativeSetTune(long ctx, int[] values);
    private native void nativeSetPanelPlace(long ctx, int panel, float[] place);
    private native void nativeUploadHelp(long ctx, ByteBuffer sheet, int id);
    private native void nativeSetEyeRes(long ctx, int mode, int value, int panelW, int panelH);
    // The Diorama tab's strip of values and thumbs, and the values it shows
    private native void nativeUploadCogTune(long ctx, ByteBuffer strip, int[] values);
    // The 3D switch's third face, the diorama
    private native void nativeUploadDioButton(long ctx, ByteBuffer face);
    // Its stats line, null while the screen shows
    private native String nativeGetDioramaLine(long ctx);
    // Round 9 test 2: the frame's layers while the settings panel is open
    private native String nativeGetLayerLine(long ctx);
    // A new rate mid session, from the 3D tab or the Auto rate governor
    private native void nativeSetDepthRateLive(long ctx, float perSecond, boolean byAuto);
    // Which of the 3D tab's rate cells rings, -1 for none
    private native void nativeSetRateCell(long ctx, int cell);
    // Frame loop, with a new frame in hand: whether it is the one to capture
    // for the depth model. force takes it whatever the timing says.
    private native boolean nativeDepthDue(long ctx, boolean force);
    // What the governor has the model running at now, maps a second
    private native float nativeGetDepthTarget(long ctx);
    // Every rate the display offers, empty where the runtime does not say
    private native float[] nativeGetOfferedRates(long ctx);
    private native void nativeDestroy(long ctx);
    // The edge work: hole fill, merge, iw3's edge dilation, the inpaint
    // layer's short side and rate, and what they cost
    private native void nativeSetHoles(long ctx, int fill, boolean merge, int dilation,
                                       int inpaintShort, int inpaintRate);
    private native float nativeGetDilateMs(long ctx);
    private native int nativeGetInpaintSize(long ctx);
    // The inpaint network's hand offs, see xr_netfill_gl.c
    private native boolean nativeBindNetContext(long ctx);
    private native void nativeUnbindNetContext(long ctx);
    private native void nativeNetFillSet(long ctx, int shortSide, float rate, long staleNs);
    private native boolean nativeNetFillRequest(long ctx, int eye, int shortSide);
    private native void nativeNetFillCancel(long ctx);
    private native int nativeNetFillWait(long ctx, int timeoutMs);
    private native int nativeNetFillTake(long ctx, ByteBuffer input, int timeoutMs);
    private native long nativeNetFillCaptureAgeNs(long ctx);
    private native boolean nativeNetFillPut(long ctx, ByteBuffer output, int eye, int w, int h);
    private native int nativeNetFillShown(long ctx);
    // What the app is in the middle of, written to the log by a fatal signal
    // handler should the process die in native code; null for nothing
    static native void nativeSetLastWords(String words);

    public boolean start(final Activity activity, final int videoWidth, final int videoHeight,
                         final PreferenceConfiguration prefs) {
        final CountDownLatch initLatch = new CountDownLatch(1);
        final boolean[] initOk = new boolean[1];

        renderThread = new Thread() {
            @Override
            public void run() {
                try {
                    runSession();
                } finally {
                    finishRenderThread();
                }
            }

            private void runSession() {
                // Submission has to land inside the compositor's frame window,
                // so this thread cannot sit behind the decoder or the depth
                // worker the way an unprioritised thread would. Thread's own
                // setPriority only changes the JVM's bookkeeping, not the
                // Linux scheduler, so the real call goes through Process.
                Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_DISPLAY);

                // Before init, so everything the session setup finds ends up
                // in the log too
                nativeSetFileLog(FileLog.getLogPath(), FileLog.getLevel());

                // The depth staging is allocated at the input size of the
                // export this headset loads, so the route is settled here,
                // before any of it is built. The test patterns run at the
                // default model's size.
                MidasDepthSource.Spec depthSpec = MidasDepthSource.specFor(prefs.vrDepthModel);
                MidasDepthSource.Route depthRoute =
                        depthSpec.route(PreferenceConfiguration.isXr2Gen1Headset());
                DepthSize mapSize = depthRoute.size;
                // ZipDepth on a Gen 2 headset resizes mid session to any
                // input, so its staging is reserved for the largest and the
                // model starts on the short side chosen, Auto on Medium, at
                // the stream's shape until the crop says otherwise
                detailSteps = MidasDepthSource.hasDetailSteps(depthRoute);
                if (detailSteps) {
                    detailChoice = DepthDetail.clampChoice(prefs.vrDepthDetail);
                    guardContext = activity.getApplicationContext();
                    readDetailGuard(guardContext);
                    detailRunning = DepthDetailGuard.startSide(detailChoice, detailBroken);
                    int startStep = DepthDetail.isAuto(detailChoice)
                            ? DepthDetail.nearestStep(detailRunning) : DepthDetail.AUTO_START;
                    detailGovernor = new DepthDetailGovernor(startStep);
                    detailGovernor.capAt(DepthDetailGuard.highestAllowed(detailBroken), 0);
                    float streamAspect = videoHeight > 0 ? videoWidth / (float)videoHeight
                            : DepthInput.WIDE;
                    depthRoute = depthRoute.at(DepthInput.forPicture(detailRunning, streamAspect));
                    mapSize = DepthInput.reserve();
                }
                holeFill = prefs.vrHoleFill;
                holeMerge = prefs.vrHoleMerge;
                edgeDilation = prefs.vrEdgeDilation;
                inpaintShort = prefs.vrInpaintShort;
                inpaintRate = prefs.vrInpaintRate;
                nativeSetGpuPriority(prefs.vrGpuPriority);
                nativeSetDisplayPrefs(prefs.vrDisplayRate, prefs.vrDioramaEveryRefresh);
                nativeCtx = nativeInit(activity, videoWidth, videoHeight, prefs.fps,
                        prefs.vrDepthMode, mapSize.width, mapSize.height,
                        prefs.vrDepthDebug, prefs.vrConvergence, prefs.vrDepthScale,
                        prefs.vrHandTracking, prefs.vrSharpening, prefs.vrSupersampling,
                        prefs.enablePerfOverlay,
                        prefs.vrAmbilight, prefs.vrAmbilightLevel, prefs.vrRoomLight,
                        prefs.vrEnvResTier);
                if (nativeCtx == 0) {
                    initLatch.countDown();
                    return;
                }

                prefsContext = activity.getApplicationContext();
                gazeAllowed = EyeTrackingPermission.gazeAllowed(prefsContext);
                // Kept for a report, which can be made long after this session,
                // and a failed start before it no longer says how VR stands
                SharedPreferences.Editor kept =
                        PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                                .remove(BugReport.START_FAILURE_PREF);
                String runtime = nativeGetRuntime(nativeCtx);
                if (runtime != null) {
                    kept.putString(BugReport.RUNTIME_PREF, runtime);
                }
                kept.apply();
                // For the frame rate list, which can only ask the Android
                // display otherwise
                XrDisplayRates.remember(prefsContext, nativeGetOfferedRates(nativeCtx));
                // Held on to rather than only read here: the stats toggle on
                // the panel writes back to this same instance, which is the one
                // the decoder's stats path checks
                prefConfig = prefs;
                nativeSetDepthDefaults(nativeCtx, depthSpec.defaultSeparation,
                        depthSpec.defaultConvergence,
                        DepthPresets.values(depthSpec.defaultSeparation));
                nativeSetPicture(nativeCtx, prefs.vrPicture);
                rateAuto = prefs.vrDepthRateAuto;
                rateGovernor = new DepthRateGovernor(prefs.vrDepthRate);
                nativeSetDepthRate(nativeCtx, rateAuto ? rateGovernor.rate() : prefs.vrDepthRate,
                        !rateAuto);
                nativeSetRateCell(nativeCtx, rateAuto ? DEPTH_RATE_CELL_AUTO
                        : XrPanels.cellForRate(prefs.vrDepthRate));
                nativeSetBoundaryHide(nativeCtx, prefs.vrHideBoundary);
                cropVideoW = videoWidth;
                cropVideoH = videoHeight;
                cropMode = prefs.vrCropMode;
                cropCustom = prefs.vrCropCustom;
                barDetector = new BlackBarDetector(BARS_W, BARS_H);
                applyCrop("session start");
                nativeSetDetailAndCrop(nativeCtx, detailSteps ? DepthDetail.cellFor(detailChoice)
                        : -1, detailSteps, cropMode);
                nativeSetHoles(nativeCtx, holeFill, holeMerge, edgeDilation, inpaintShort,
                        inpaintRate);
                FileLog.event("depth edges: dilation " + edgeDilation + ", holes "
                        + HoleFill.name(holeFill) + (holeMerge ? " merged" : "")
                        + ", inpaint short " + inpaintShort + " at "
                        + HoleFill.rateName(inpaintRate) + ", inpaint net short "
                        + prefs.vrInpaintNetShort + " at "
                        + InpaintNet.rateName(prefs.vrInpaintNetRate));
                netShort = prefs.vrInpaintNetShort;
                netRate = prefs.vrInpaintNetRate;
                readNetGuard(activity.getApplicationContext());
                netWarning = InpaintNetGuard.warning(netShort, netBroken, netStable);
                nativeNetFillSet(nativeCtx, netShort, netRate,
                        InpaintNet.fillStaleNs(netRate, 0, 0));
                applyDiorama();
                restoreScreenPose();
                restoreKbPlace();
                startEnvironment(prefs);
                // A few milliseconds here, and the first frame has it
                long splashStartNs = System.nanoTime();
                pendingSplash.set(panels.buildSplash());
                LimeLog.info("Splash sheet drawn in "
                        + msPer(System.nanoTime() - splashStartNs, 1) + " ms, "
                        + SPLASH_ROWS + " rows");

                File captureDir = activity.getExternalFilesDir(null);
                if (captureDir != null) {
                    nativeSetCaptureDir(nativeCtx, captureDir.getAbsolutePath());
                }

                // The EGL context is current on this thread now, so the
                // SurfaceTexture attaches to it here
                surfaceTexture = new SurfaceTexture(nativeGetTexId(nativeCtx));
                surfaceTexture.setDefaultBufferSize(videoWidth, videoHeight);
                surfaceTexture.setOnFrameAvailableListener(XrRenderer.this);
                inputSurface = new Surface(surfaceTexture);

                if (prefs.vrDepthMode == DEPTH_MODE_MODEL) {
                    FileLog.event("depth model "+depthSpec.name+", "+depthRoute.label()
                            +", map "+depthRoute.size
                            +(detailSteps ? ", detail "+DepthDetail.name(detailChoice)
                                    +", short side "+detailRunning+", staging reserved for "
                                    +mapSize : ""));
                    startDepthThread(activity, depthSpec, depthRoute);
                    if (holeFill == HOLE_FILL_NET) {
                        startNetThread();
                    }
                }

                initOk[0] = true;
                initLatch.countDown();

                // Read before the context goes, and only where the runtime
                // ended the loop rather than a stop asked for here
                String endedFor = null;
                if (runFrameLoop(prefs)) {
                    String reason = nativeGetExitReason(nativeCtx);
                    endedFor = reason != null ? reason : "unknown";
                }
                // The session is over, so the pad comes out with it
                unplugPad();

                stopNetThread();
                stopDepthThread();
                XrClickSound click;
                synchronized (clickLock) {
                    clickSessionOver = true;
                    click = clickSound;
                    clickSound = null;
                }
                if (click != null) {
                    click.release();
                }

                // Tear down on the same thread that owns the GL context, and
                // under the lock so a stats report cannot land on a context
                // that is halfway through being freed. The SurfaceTexture
                // and Surface stay alive for the codec until cleanup().
                synchronized (nativeLock) {
                    long ctx = nativeCtx;
                    nativeCtx = 0;
                    nativeDestroy(ctx);
                }

                // With the session gone, so the activity's stop finds this
                // thread done rather than waiting on it
                if (endedFor != null) {
                    LimeLog.warning("VR session ended by the runtime: " + endedFor);
                    SessionListener listener = sessionListener;
                    if (listener != null) {
                        listener.onVrSessionEnded(endedFor);
                    }
                }
            }
        };
        renderThread.setName("Video - XR Renderer");
        renderThread.start();

        boolean initFinished;
        try {
            // Session setup can take a moment on a cold runtime
            initFinished = initLatch.await(INIT_WAIT_SECONDS, TimeUnit.SECONDS);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            initFinished = false;
        }

        if (!initFinished || !initOk[0]) {
            LimeLog.severe("XR renderer init failed");
            XrStartFailure failure = initFinished
                    ? XrStartFailure.fromNative(nativeTakeStartFailure())
                    : XrStartFailure.timedOut(INIT_WAIT_SECONDS);
            keepStartFailure(activity, failure);
            startFailure = failure;
            prepareForStop();
            cleanup();
            return false;
        }

        LimeLog.info("XR renderer initialized at "+videoWidth+"x"+videoHeight);
        return true;
    }

    /** Where the start stopped, once start has returned false; null before that. */
    public XrStartFailure getStartFailure() {
        return startFailure;
    }

    // The whole of a failed start in one block of the log, and kept for a
    // report, which on a headset with no session can only be made from the
    // 2d settings later
    private static void keepStartFailure(Activity activity, XrStartFailure failure) {
        LimeLog.severe(failure.block(null));
        String when = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(new Date());
        PreferenceManager.getDefaultSharedPreferences(activity.getApplicationContext()).edit()
                .putString(BugReport.START_FAILURE_PREF, failure.block(when)).apply();
    }

    /**
     * Inference is longer than a display frame, so it lives on its own
     * thread with its own context in the render context's share group. The
     * frame loop hands over a captured frame and carries on submitting. The
     * stage thread, started here once the model has loaded, turns captures
     * into model input and model output into maps around the model's runs.
     */
    private void startDepthThread(final Activity activity, final MidasDepthSource.Spec spec,
                                  final MidasDepthSource.Route route) {
        depthThread = new Thread() {
            @Override
            public void run() {
                // A little above the default so a busy system does not starve
                // inference behind everything else, but deliberately not
                // BACKGROUND: that cpuset is little cores only on this SoC and
                // would make a model run slower in wall clock, not faster
                Process.setThreadPriority(Process.THREAD_PRIORITY_MORE_FAVORABLE);

                if (!nativeBindDepthContext(nativeCtx)) {
                    nativeDepthGaveUp(nativeCtx);
                    return;
                }

                DepthSource source = null;
                try {
                    ByteBuffer[] inputs = new ByteBuffer[DEPTH_PAIRS];
                    ByteBuffer[] outputs = new ByteBuffer[DEPTH_PAIRS];
                    for (int i = 0; i < DEPTH_PAIRS; i++) {
                        inputs[i] = nativeGetModelInput(nativeCtx, i);
                        outputs[i] = nativeGetModelOutput(nativeCtx, i);
                        if (inputs[i] == null || outputs[i] == null) {
                            LimeLog.severe("Depth staging buffers missing");
                            nativeDepthGaveUp(nativeCtx);
                            return;
                        }
                    }

                    MidasDepthSource model = new MidasDepthSource(route);
                    source = model;
                    // Round 12: where each run's picture summary goes, for the
                    // learned range's picture aware head
                    ByteBuffer[] summaries = new ByteBuffer[DEPTH_PAIRS];
                    for (int i = 0; i < DEPTH_PAIRS; i++) {
                        summaries[i] = nativeGetModelSummary(nativeCtx, i);
                    }
                    model.setSummaryBuffers(summaries);
                    // Round 13: each size runs in a low priority GL context of
                    // its own, so a model run on the GPU gives way to frames
                    model.setThreadHook(new ShapedModelPool.ThreadHook() {
                        @Override
                        public Object start() {
                            long gl = nativeBindModelGl(nativeCtx);
                            return gl != 0 ? Long.valueOf(gl) : null;
                        }

                        @Override
                        public void end(Object token) {
                            if (token instanceof Long) {
                                nativeUnbindModelGl((Long)token);
                            }
                        }
                    });
                    // Each size is built on a thread of its own, the first
                    // waited for here and every later one in the background,
                    // its breadcrumbs written right before its build
                    model.setCacheCapacity(prefConfig != null ? prefConfig.vrModelCache
                            : ShapedModelPool.CAPACITY_DEFAULT);
                    // Round 11: fp32 on the GPU when asked for, for an A/B
                    LiteRtShapedModel.gpuFp32 = prefConfig != null && prefConfig.vrDepthFp32;
                    if (detailSteps) {
                        model.setBuildListener(new ShapedModelPool.Listener() {
                            @Override
                            public void beforeBuild(DepthSize size) {
                                sayBeforeFirstMaps(size, depthModel == null
                                        ? "the session's first maps" : "building in the background");
                            }
                        });
                    }
                    if (!source.initialize(activity, inputs, outputs)) {
                        // The depth texture keeps the flat map it was
                        // initialized with, so zero disparity, and the
                        // stream stays watchable
                        LimeLog.severe("Depth source init failed, stereo will be flat");
                        nativeDepthGaveUp(nativeCtx);
                        return;
                    }
                    // With detail steps the size has a line of its own, since
                    // it moves; a model with one size keeps it here
                    depthLabel = spec.name+(detailSteps ? "" : " "+route.size)+" "
                            +model.runtimeLabel();
                    modelSize = model.size();
                    modelRuntime = model.runtimeLabel();

                    depthModel = model;
                    startDepthStage(source);
                    depthReady = true;
                    runDepthModel(model);
                } finally {
                    depthReady = false;
                    depthModel = null;
                    // The stage thread uses the native context too, so it is
                    // over before this thread is, which is what
                    // stopDepthThread waits on
                    stopDepthStage();
                    if (source != null) {
                        source.release();
                    }
                    // A session that ends on its own is no crash
                    clearDetailTrial();
                    nativeUnbindDepthContext(nativeCtx);
                }
            }
        };
        depthThread.setName("Video - XR Depth");
        depthThread.start();
    }

    /**
     * The stage thread, on the third context in the share group: it reads
     * each capture back into its pair's model input and uploads each map,
     * both while the model runs on the other pair.
     */
    private void startDepthStage(final DepthSource source) {
        depthStageThread = new Thread() {
            @Override
            public void run() {
                // As the depth thread, for the same reason: a map that waits
                // on this waits a turn of the model after it
                Process.setThreadPriority(Process.THREAD_PRIORITY_MORE_FAVORABLE);
                if (!nativeBindDepthStageContext(nativeCtx)) {
                    LimeLog.severe("Depth stage context would not bind, stereo will stay as it is");
                    nativeDepthGaveUp(nativeCtx);
                    return;
                }
                try {
                    runDepthStage(source);
                } finally {
                    nativeUnbindDepthStageContext(nativeCtx);
                }
            }
        };
        depthStageThread.setName("Video - XR Depth stage");
        depthStageThread.start();
    }

    /** Ends the stage thread and waits for it, whatever it is part way through. */
    private void stopDepthStage() {
        Thread stage = depthStageThread;
        if (stage == null) {
            return;
        }
        synchronized (depthLock) {
            depthExit = true;
            depthLock.notifyAll();
        }
        boolean interrupted = false;
        while (stage.isAlive()) {
            try {
                stage.join();
            } catch (InterruptedException e) {
                interrupted = true;
            }
        }
        if (interrupted) {
            Thread.currentThread().interrupt();
        }
        depthStageThread = null;
    }

    /** The depth thread's loop: the model, on whichever pair is staged. */
    private void runDepthModel(MidasDepthSource source) {
        while (true) {
            int pair;
            synchronized (depthLock) {
                while (true) {
                    if (depthExit) {
                        return;
                    }
                    pair = pairs.takeToRun();
                    if (pair >= 0) {
                        break;
                    }
                    try {
                        depthLock.wait();
                    } catch (InterruptedException e) {
                        Thread.currentThread().interrupt();
                        return;
                    }
                }
            }

            // A capture at another size resizes the model to it first. One
            // that will not load leaves the capture without a map and its
            // short side out of Auto's reach for the rest of the session.
            boolean ok = true;
            DepthSize wanted = pairSize[pair];
            if (detailSteps && wanted != null && !wanted.equals(source.size())) {
                if (source.pooled()) {
                    // The frame loop only captures at sizes the pool has, so
                    // this is a swap; one dropped since makes no map, and
                    // the next capture asks again
                    ok = source.shapeReady(wanted)
                            && source.switchTo(source.routeAt(wanted), pair);
                }
                else {
                    sayBeforeFirstMaps(wanted, "moving from " + source.size());
                    if (!source.switchTo(source.routeAt(wanted), pair)) {
                        detailDropped = DepthInput.shortSide(wanted);
                        ok = false;
                    }
                }
                modelSize = source.size();
                modelRuntime = source.runtimeLabel();
                modelSwitchMs = source.getSwitchMs();
            }
            boolean ran = ok && source.estimate(pair);
            if (ran && source.pooled()) {
                // A size that moved itself to the cpu on its own thread
                modelRuntime = source.runtimeLabel();
            }
            if (ok && !ran && detailSteps && source.fallBackToCpu(pair)) {
                // A size the GPU built but would not run goes on the CPU
                // instead of being refused, and the overlay says so
                modelRuntime = source.runtimeLabel();
                ran = source.estimate(pair);
            }
            ok = ran;
            if (ok && detailSteps) {
                detailTrialMap(DepthInput.shortSide(source.size()));
            }
            long inferenceNs = (long)(source.getLastInferenceMs() * 1000000.0f);
            if (ok) {
                lastInferenceMs = source.getLastInferenceMs();
            }

            synchronized (depthLock) {
                pairInferenceNs[pair] = inferenceNs;
                pairs.ran(pair, ok);
                depthLock.notifyAll();
            }
        }
    }

    /**
     * The stage thread's loop. A capture waiting to be read back goes first,
     * since the model may be waiting on it; otherwise the oldest pair in
     * flight, once the model is done with it, is uploaded or dropped, so the
     * maps go up in the order their frames came.
     */
    private void runDepthStage(DepthSource source) {
        long runs = 0, skipped = 0;
        long inferenceNs = 0, uploadNs = 0, captureNs = 0, worstNs = 0;
        long periodNs = 0, periods = 0, lastMapNs = 0;

        while (true) {
            int pair;
            boolean finish;
            boolean ok = false;
            synchronized (depthLock) {
                while (true) {
                    if (depthExit) {
                        return;
                    }
                    pair = pairs.takeToFinish();
                    if (pair >= 0) {
                        finish = true;
                        break;
                    }
                    pair = pairs.takeToUpload();
                    if (pair >= 0) {
                        ok = pairs.made(pair);
                        finish = false;
                        break;
                    }
                    try {
                        depthLock.wait();
                    } catch (InterruptedException e) {
                        Thread.currentThread().interrupt();
                        return;
                    }
                }
            }

            if (finish) {
                // The frame loop only queued the readback. This is where it
                // is waited on and turned into the model input, on a thread
                // with no frame to miss, while the model runs the other pair.
                long start = System.nanoTime();
                long finishNs = nativeFinishDepthCapture(nativeCtx, pair);
                synchronized (depthLock) {
                    pairStartNs[pair] = start;
                    pairFinishNs[pair] = finishNs;
                    pairInferenceNs[pair] = 0;
                    // With nothing to run the model on, it waits its turn
                    // among the maps to be dropped
                    pairs.finished(pair, finishNs >= 0);
                    depthLock.notifyAll();
                }
                continue;
            }

            long upload = 0;
            if (ok) {
                upload = nativeUploadDepth(nativeCtx, pair);
                publishedFrameIndex = pairFrameIndex[pair];
                publishedFrameNs = pairFrameNs[pair];
            }
            else {
                nativeDropDepth(nativeCtx, pair);
            }
            long end = System.nanoTime();
            long capture = pairCaptureNs[pair] + Math.max(0, pairFinishNs[pair]);
            long inference = pairInferenceNs[pair];
            // From the readback being finished to the map going up, the waits
            // for the model and for this thread included
            long total = end - pairStartNs[pair];

            synchronized (depthLock) {
                pairs.freed(pair);
                skipped += skippedFrames;
                skippedFrames = 0;
                depthLock.notifyAll();
            }

            if (!ok) {
                continue;
            }

            mapsMade.incrementAndGet();
            mapsInferenceNs.addAndGet(inference);
            long gap = lastMapNs == 0 ? 0 : end - lastMapNs;
            lastMapNs = end;
            captureNs += capture;
            inferenceNs += inference;
            uploadNs += upload;
            if (total > worstNs) {
                worstNs = total;
            }
            if (gap > 0 && gap < DEPTH_PERIOD_GAP_NS) {
                periodNs += gap;
                periods++;
            }
            if (++runs == DEPTH_STATS_INTERVAL) {
                LimeLog.info("Depth stage ("+(source.isGpuAccelerated() ? "GPU" : "CPU")
                        +"): capture "+msPer(captureNs, runs)
                        +" ms, inference "+msPer(inferenceNs, runs)
                        +" ms, upload "+msPer(uploadNs, runs)
                        +" ms, worst "+msPer(worstNs, 1)
                        +" ms, period "+(periods == 0 ? "0" : msPer(periodNs, periods))
                        +" ms, "+mapsPerSecond(periodNs, periods)
                        +" maps/s (target "+nativeGetDepthTarget(nativeCtx)
                        +"), frames skipped while busy "+skipped);
                lastDepthSkips = (int)skipped;
                lastMapsPerSecond = periodNs <= 0 ? 0.0f : (float)(periods * 1e9 / periodNs);
                runs = 0;
                skipped = 0;
                periods = 0;
                captureNs = inferenceNs = uploadNs = worstNs = periodNs = 0;
            }
        }
    }

    /** Maps a second over that many gaps between maps, one decimal, 0 for none. */
    private static String mapsPerSecond(long periodNs, long periods) {
        return periodNs <= 0 ? "0" : String.format("%.1f", periods * 1e9 / periodNs);
    }

    private void stopDepthThread() {
        if (depthThread == null) {
            return;
        }
        synchronized (depthLock) {
            depthExit = true;
            depthLock.notifyAll();
        }
        // The context is freed the moment this returns, and the thread uses
        // it, so a slow inference is waited out however long it takes rather
        // than left running on memory that is about to go. The stage thread
        // uses it too, and the depth thread waits that out before it ends.
        boolean interrupted = false;
        try {
            depthThread.join(2000);
        } catch (InterruptedException e) {
            interrupted = true;
        }
        if (depthThread.isAlive()) {
            LimeLog.warning("XR depth thread did not stop in time, waiting for it");
            while (depthThread.isAlive()) {
                try {
                    depthThread.join();
                } catch (InterruptedException e) {
                    interrupted = true;
                }
            }
        }
        if (interrupted) {
            Thread.currentThread().interrupt();
        }
        depthThread = null;
    }

    // True where the runtime ended the loop, false where a stop asked for here did
    private boolean runFrameLoop(PreferenceConfiguration prefs) {
        float distance = prefs.vrDistance / 10.0f;
        float quadWidth = prefs.vrScreenSize / 10.0f;
        float curvature = prefs.vrCurvature / 100.0f;
        // Stored as tenths of a percent of frame width
        float separation = prefs.vrStereoSeparation / 1000.0f;
        boolean eyeSwap = prefs.vrEyeSwap;
        boolean pointer = prefs.vrPointer;
        boolean gaze = prefs.vrGaze;

        long ageFrames = 0, ageNs = 0, ageSamples = 0, worstAgeNs = 0;
        // When the 3D last came back on. Until a map captured since then is
        // up, the live one is from before it went off, and its age says how
        // long the 3D was off rather than how far behind the depth is.
        long stereoBackNs = 0;

        while (!stopping) {
            int r = nativeWaitBeginFrame(nativeCtx);
            if (r == FRAME_EXIT) {
                return !stopping;
            }
            trackPresence();
            if (r == FRAME_IDLE) {
                // Native side slept already while the session is not running.
                // The click's track is kept fed regardless, so it is playing
                // when the session comes back.
                XrClickSound click = clickSound;
                if (click != null) {
                    click.feed();
                }
                continue;
            }

            if (!focusedOnce && nativeHasBeenFocused(nativeCtx)) {
                focusedOnce = true;
            }

            // Read fresh each frame rather than once on the way in: the panel's
            // row writes it back to this same object, and the space is picked
            // from it on both sides of the frame, so a press takes effect on
            // the next one with no native state to keep in step.
            boolean headLocked = prefs.vrHeadLocked;

            // Each word from the host arms the controllers on this pass
            long rumble = rumbleWord;
            if (rumble != rumbleHanded) {
                rumbleHanded = rumble;
                nativeSetRumble(nativeCtx, XrPad.rumbleLow(rumble), XrPad.rumbleHigh(rumble));
            }

            // The pointer sleep row on the panel writes back to this same
            // object, so it is read fresh each frame like head lock
            nativeUpdateInput(nativeCtx, distance, quadWidth, curvature, headLocked,
                    pointer, gaze && gazeAllowed, prefs.vrPointerSleep, inputState);
            headYaw = inputState[IN_HEAD_YAW];
            dispatchInput();
            updateReport();
            updateCogReadout();
            updateCogMarks();
            updateCogClock();
            updateKeyboardSheet();
            updateToast();
            updateClickSound(prefs);

            // Switched off, the warp draws flat and the model is left idle.
            // Back on, it wants a map of what is showing now, so the frame in
            // hand is captured at once whatever the depth rate says.
            boolean stereoOn = inputState[IN_STEREO] != 0.0f;
            boolean stereoBack = stereoOn && !stereoLive;
            stereoLive = stereoOn;
            if (stereoBack) {
                stereoBackNs = System.nanoTime();
            }

            boolean newFrame = pendingFrames.getAndSet(0) > 0;
            if (newFrame) {
                surfaceTexture.updateTexImage();
                surfaceTexture.getTransformMatrix(texMatrix);

                if (depthReady && stereoOn) {
                    // By time since the last capture rather than by frame
                    // count, so the model's rate does not follow the stream's
                    if (nativeDepthDue(nativeCtx, stereoBack)) {
                        startDepthCapture();
                    }
                    if (publishedFrameNs != 0 && publishedFrameNs >= stereoBackNs) {
                        long age = System.nanoTime() - publishedFrameNs;
                        // Smoothed for the overlay, the raw value swings a lot
                        // between one inference landing and the next
                        float ageMs = age / 1000000.0f;
                        lastDepthAgeMs = lastDepthAgeMs == 0.0f ? ageMs
                                : lastDepthAgeMs * 0.95f + ageMs * 0.05f;
                        ageFrames += videoFrameIndex - publishedFrameIndex;
                        ageNs += age;
                        ageSamples++;
                        if (age > worstAgeNs) {
                            worstAgeNs = age;
                        }
                        if (ageSamples == DEPTH_AGE_INTERVAL) {
                            LimeLog.info("Depth age: "+String.format("%.1f", ageFrames
                                    / (double)ageSamples)+" video frames, "
                                    +msPer(ageNs, ageSamples)+" ms avg, "
                                    +msPer(worstAgeNs, 1)+" ms worst");
                            ageFrames = ageNs = ageSamples = worstAgeNs = 0;
                        }
                    }
                }
                videoFrameIndex++;
            }
            else if (stereoBack && depthReady && videoFrameIndex > 0) {
                // Nothing new from the decoder, so the frame still latched
                nativeDepthDue(nativeCtx, true);
                startDepthCapture();
            }
            if (newFrame) {
                sampleBars();
            }
            if (depthReady && stereoOn) {
                stepDetail();
                stepRate();
            }
            ByteBuffer splash = pendingSplash.getAndSet(null);
            if (splash != null) {
                nativeUploadSplash(nativeCtx, splash);
            }

            // Upload here rather than from the reporting thread, since this is
            // the thread that owns the GL context
            ByteBuffer overlay = pendingOverlay.getAndSet(null);
            if (overlay != null) {
                nativeUploadOverlay(nativeCtx, overlay, OVERLAY_WIDTH, OVERLAY_HEIGHT, overlayUsedW,
                        overlayUsedH);
            }

            ByteBuffer grid = pendingPickerArt.getAndSet(null);
            ByteBuffer button = pendingEnvButton.getAndSet(null);
            if (grid != null || button != null) {
                nativeUploadPicker(nativeCtx, grid, button, ENV_CELL_COUNT);
            }

            ByteBuffer[] cogSheets = pendingCogSheets.getAndSet(null);
            ByteBuffer cog = pendingCogButton.getAndSet(null);
            if (cogSheets != null || cog != null) {
                nativeUploadCog(nativeCtx, cogSheets, cog);
            }

            ByteBuffer[] kbSheets = pendingKbSheets.getAndSet(null);
            ByteBuffer kbButton = pendingKbButton.getAndSet(null);
            if (kbSheets != null || kbButton != null) {
                nativeUploadKeyboard(nativeCtx, kbSheets, kbButton, kbKeyRects, kbCodes, kbCropW,
                        kbStartState);
                kbStartState = -1;
                kbArtUp |= kbSheets != null;
            }

            ByteBuffer exitButton = pendingExitButton.getAndSet(null);
            ByteBuffer exitPlain = pendingExitPlain.getAndSet(null);
            ByteBuffer exitHot = pendingExitHot.getAndSet(null);
            ByteBuffer cancelHot = pendingCancelHot.getAndSet(null);
            if (exitButton != null || exitPlain != null || exitHot != null || cancelHot != null) {
                nativeUploadExit(nativeCtx, exitButton, exitPlain, exitHot, cancelHot);
            }

            ByteBuffer hint = pendingHandHint.getAndSet(null);
            if (hint != null) {
                nativeUploadHandHint(nativeCtx, hint);
            }

            ByteBuffer kofi = pendingKofi.getAndSet(null);
            if (kofi != null) {
                nativeUploadKofi(nativeCtx, kofi);
            }

            ByteBuffer stereoOff = pendingStereoOff.getAndSet(null);
            ByteBuffer stereoOnArt = pendingStereoOn.getAndSet(null);
            if (stereoOff != null && stereoOnArt != null) {
                nativeUploadStereoButton(nativeCtx, stereoOff, stereoOnArt);
            }
            ByteBuffer dioArt = pendingDioButton.getAndSet(null);
            if (dioArt != null) {
                nativeUploadDioButton(nativeCtx, dioArt);
            }

            ByteBuffer rayOff = pendingRayOff.getAndSet(null);
            ByteBuffer rayOn = pendingRayOn.getAndSet(null);
            if (rayOff != null && rayOn != null) {
                nativeUploadRayButton(nativeCtx, rayOff, rayOn);
            }

            ByteBuffer aimOff = pendingAimOff.getAndSet(null);
            ByteBuffer aimOn = pendingAimOn.getAndSet(null);
            if (aimOff != null && aimOn != null) {
                nativeUploadAimButton(nativeCtx, aimOff, aimOn);
            }

            ByteBuffer padOff = pendingPadOff.getAndSet(null);
            ByteBuffer padOn = pendingPadOn.getAndSet(null);
            if (padOff != null && padOn != null) {
                nativeUploadPadButton(nativeCtx, padOff, padOn);
            }

            ByteBuffer controller = pendingControllerModel.getAndSet(null);
            if (controller != null) {
                nativeUploadControllerModel(nativeCtx, controller, controller.remaining());
            }

            RoomAssets room = pendingRoom.getAndSet(null);
            if (room != null) {
                nativeUploadRoomModel(nativeCtx, room.mesh, room.meshBytes, room.cell);
                for (int slot = 0; slot < room.atlases.length; slot++) {
                    nativeUploadRoomAtlas(nativeCtx, room.atlases[slot], room.cell, slot);
                }
            }

            nativeEndFrame(nativeCtx, newFrame, texMatrix, distance, quadWidth, curvature,
                    headLocked, separation, eyeSwap, passthroughOn);
        }
        return false;
    }

    /**
     * Settles on a starting environment, then hands the slow half to another
     * thread: reading a room and drawing the panels take long enough that doing
     * it here would hold up the first frame and hang the shell on its loading
     * screen.
     */
    private void startEnvironment(PreferenceConfiguration prefs) {
        panels = new XrPanels(prefsContext, prefs.vrGamepadToggle);

        SharedPreferences saved = PreferenceManager.getDefaultSharedPreferences(prefsContext);
        int id = saved.getInt(PreferenceConfiguration.VR_ENVIRONMENT_ID_PREF_STRING, -1);
        if (id < 0) {
            // An install from before the ids has a cell instead, which only
            // means anything read against the layout it was written under. The
            // old key is left where it is, since nothing costs less than a
            // stale int and an older build can still start on it.
            int legacy = saved.getInt(PreferenceConfiguration.VR_ENVIRONMENT_PREF_STRING, -1);
            if (EnvironmentIds.idForLegacyCell(legacy) >= 0) {
                id = EnvironmentIds.idForLegacyCell(legacy);
                saved.edit()
                        .putInt(PreferenceConfiguration.VR_ENVIRONMENT_ID_PREF_STRING, id)
                        .apply();
            }
        }

        int cell = EnvironmentIds.startCell(id, prefs.vrPassthrough);
        if (id >= 0 && EnvironmentIds.cellForId(id) < 0) {
            // A photo or a room this build no longer has. Saying so once and
            // writing the void back keeps it from being said every launch.
            FileLog.event("environment id " + id + " is no longer offered, starting in the void");
            saved.edit()
                    .putInt(PreferenceConfiguration.VR_ENVIRONMENT_ID_PREF_STRING,
                            EnvironmentIds.idForCell(cell))
                    .apply();
        }
        environmentChoice = cell;
        passthroughOn = cell == ENV_CELL_PASSTHROUGH;
        nativeSetEnvironment(nativeCtx, cell);

        // Every room's own Room tab values at once, so the picker can move
        // between rooms without asking again
        for (int roomCell = 0; roomCell < ENV_CELL_COUNT; roomCell++) {
            if (!EnvironmentIds.isRoomCell(roomCell)) {
                continue;
            }
            PreferenceConfiguration.RoomLevels levels = PreferenceConfiguration.readRoomLevels(
                    saved, EnvironmentIds.idForCell(roomCell));
            nativeSetRoomLevels(nativeCtx, roomCell, levels.brightness, levels.glow,
                    levels.light, levels.screen);
        }
        cogReadout = new XrPanels.Readout();
        cogTune = new XrPanels.TuneStrip();
        // Nothing drawn yet, so the first look at either tab draws it
        Arrays.fill(readoutDrawn, -2);
        toast = new XrPanels.Toast();
        cogMarks = new XrPanels.Marks();
        cogClock = new XrPanels.ClockStrip();
        clock = new XrClock(prefsContext);
        // Nothing drawn yet, so the first look at the tab draws them
        Arrays.fill(marksDrawn, -2);
        nativeSetClickSound(nativeCtx, prefs.vrClickSound);
        nativeSetShowRay(nativeCtx, prefs.vrShowRay);
        nativeSetHeadAim(nativeCtx, prefs.vrHeadAim, prefs.vrHeadAimSensitivity,
                prefs.vrHeadAimDeadZone);
        // Every session starts as the pointer, and the shortcut chosen is the
        // one way the controllers switch themselves
        nativeSetGamepad(nativeCtx, prefs.vrGamepadToggle, prefs.deadzonePercentage);
        nativeSetControllerModel(nativeCtx, prefs.vrControllerModel);
        final boolean handHint = prefs.vrHandTracking && !prefs.vrHandLockHintSeen;
        nativeSetHandHint(nativeCtx, handHint);

        final int startRoom = cell;
        final int roomTicketAtStart;
        synchronized (roomLock) {
            roomTicketAtStart = ++roomTicket;
        }
        final boolean click = prefs.vrClickSound;
        if (click) {
            synchronized (clickLock) {
                clickSoundStarting = true;
            }
        }
        Thread loader = new Thread() {
            @Override
            public void run() {
                if (click) {
                    startClickSound();
                }
                buildPanelArt(handHint);
                pendingControllerModel.set(readAsset(CONTROLLER_MODEL));
                loadRoomAssets(startRoom, roomTicketAtStart);
            }
        };
        loader.setName("Video - XR Environment");
        loader.start();
    }

    // Every panel, drawn once and parked for the frame loop. The hand lock
    // hint only where the session may show it.
    private void buildPanelArt(boolean handHint) {
        pendingPickerArt.set(panels.buildPickerGrid());
        pendingEnvButton.set(panels.buildEnvButton());
        if (handHint) {
            pendingHandHint.set(panels.buildHandHint());
        }
        pendingKofi.set(panels.buildKofiSheet(SUPPORT_URL));

        // Curvature needs a layer type the runtime may not offer, and a slider
        // that cannot do anything is better shown greyed than hidden
        boolean curveOk;
        synchronized (nativeLock) {
            curveOk = nativeCtx != 0 && nativeGetCylinderSupported(nativeCtx);
        }
        // Same for the 3D rows with stereo turned off in settings. Their ticks
        // mark the running model's own pair.
        boolean stereoOk = prefConfig != null && prefConfig.vrDepthMode != DEPTH_MODE_OFF;
        MidasDepthSource.Spec spec = MidasDepthSource.specFor(
                prefConfig != null ? prefConfig.vrDepthModel : null);
        pendingCogSheets.set(panels.buildCogTabs(curveOk, stereoOk,
                stereoOk && prefConfig.vrDepthMode == DEPTH_MODE_MODEL && detailSteps,
                spec.defaultSeparation, spec.defaultConvergence));
        pendingCogButton.set(panels.buildCogButton());
        // The 3D switch on the bar is left out altogether without stereo:
        // there is nothing for it to switch, and the 3D tab already says why
        if (stereoOk) {
            ByteBuffer[] faces = panels.buildStereoButtons();
            pendingStereoOff.set(faces[0]);
            pendingStereoOn.set(faces[1]);
            if (prefConfig.vrDepthMode == DEPTH_MODE_MODEL) {
                pendingDioButton.set(panels.buildDioButton());
            }
        }
        ByteBuffer[] rayFaces = panels.buildRayButtons();
        pendingRayOff.set(rayFaces[0]);
        pendingRayOn.set(rayFaces[1]);
        ByteBuffer[] aimFaces = panels.buildAimButtons();
        pendingAimOff.set(aimFaces[0]);
        pendingAimOn.set(aimFaces[1]);
        ByteBuffer[] padFaces = panels.buildPadButtons();
        pendingPadOff.set(padFaces[0]);
        pendingPadOn.set(padFaces[1]);

        XrPanels.Keyboard keyboard = panels.buildKeyboard(keyboardStartState());
        kbKeyRects = keyboard.keyRects;
        kbCodes = keyboard.codes;
        kbCropW = keyboard.cropW;
        kbStartState = keyboard.startState;
        pendingKbSheets.set(keyboard.sheets);
        pendingKbButton.set(keyboard.button);

        ByteBuffer[] exit = panels.buildExitArt();
        pendingExitButton.set(exit[0]);
        pendingExitPlain.set(exit[1]);
        pendingExitHot.set(exit[2]);
        pendingCancelHot.set(exit[3]);
    }

    // A cell is worth switching to if it is one of the grid's real ones. Past
    // those the grid is blank tiles, which the native side is told about so it
    // can leave them alone.
    private static boolean cellExists(int cell) {
        return cell >= 0 && cell < ENV_CELL_COUNT;
    }

    /**
     * A cell was picked in the grid. A room is read now and shows once it has
     * landed, with the void in its place until then.
     */
    private void chooseEnvironment(int cell) {
        if (!cellExists(cell)) {
            return;
        }
        environmentChoice = cell;
        passthroughOn = cell == ENV_CELL_PASSTHROUGH;

        requestRoom(cell);
        nativeSetEnvironment(nativeCtx, cell);

        // The grid is a second way to reach the passthrough switch, so the
        // setting follows it rather than disagreeing with what is on screen.
        // The 2D settings' list keeps its choice the same way.
        EnvironmentIds.store(PreferenceManager.getDefaultSharedPreferences(prefsContext),
                EnvironmentIds.idForCell(cell));
    }

    // The mesh a baked room is built from, by the cell that shows it, or null
    // for a cell with no model behind it
    private static String roomMeshFile(int cell) {
        switch (cell) {
            case ENV_CELL_HOME_THEATER: return "home_theater.room";
            case ENV_CELL_GRAND_CINEMA: return "grand_cinema.room";
            case ENV_CELL_SYNTHWAVE: return "synthwave.room";
            default: return null;
        }
    }

    // And the atlases it is painted with, in the slot order its parts name
    // them by, already ASTC with their mip chains, so they go up as read. Each
    // room ships two sets from the same source: 4096, and 2048 for the XR2
    // Gen 1 headsets, whose rooms draw at half size and which have the least
    // memory to spare.
    private static String[] roomAtlasFiles(int cell) {
        String set = PreferenceConfiguration.isXr2Gen1Headset() ? "_lo" : "";
        switch (cell) {
            case ENV_CELL_HOME_THEATER: return new String[] { "home_theater" + set + "_0.atlas" };
            case ENV_CELL_GRAND_CINEMA: return new String[] { "grand_cinema" + set + "_0.atlas" };
            case ENV_CELL_SYNTHWAVE: return new String[] { "synthwave" + set + "_0.atlas" };
            default: return null;
        }
    }

    /**
     * Every pick lands here, room or not, so a room still being read for an
     * earlier pick is dropped rather than put up over the one chosen now. The
     * room already resident is not read again.
     */
    private void requestRoom(final int cell) {
        final int ticket;
        synchronized (roomLock) {
            ticket = ++roomTicket;
            if (roomMeshFile(cell) == null || cell == parkedRoomCell) {
                return;
            }
        }
        Thread loader = new Thread() {
            @Override
            public void run() {
                loadRoomAssets(cell, ticket);
            }
        };
        loader.setName("Video - XR Environment");
        loader.start();
    }

    /**
     * One baked room, its mesh and its atlases, read when it is picked and
     * parked for the frame loop to hand over, since that thread owns the GL
     * context and is the one that builds the geometry. Any of them failing
     * parks nothing, and the cell shows the void instead of anything broken.
     */
    private void loadRoomAssets(int cell, int ticket) {
        String meshFile = roomMeshFile(cell);
        String[] atlasFiles = roomAtlasFiles(cell);
        if (meshFile == null || atlasFiles == null) {
            return;
        }
        long started = System.nanoTime();
        ByteBuffer mesh = readAsset(ROOM_DIR + "/" + meshFile);
        if (mesh == null) {
            return;
        }

        ByteBuffer[] atlases = new ByteBuffer[atlasFiles.length];
        for (int slot = 0; slot < atlasFiles.length; slot++) {
            atlases[slot] = readAsset(ROOM_DIR + "/" + atlasFiles[slot]);
            if (atlases[slot] == null) {
                return;
            }
        }
        RoomAssets room = new RoomAssets(cell, mesh, atlases);

        synchronized (roomLock) {
            // Something else was picked while this was read
            if (ticket != roomTicket) {
                return;
            }
            pendingRoom.set(room);
            parkedRoomCell = cell;
        }
        FileLog.event("room " + meshFile + " and " + TextUtils.join(", ", atlasFiles) + " read in "
                + (System.nanoTime() - started) / 1000000 + " ms");
    }

    // A whole asset in a direct buffer, which is the only kind the native side
    // can read without a copy
    private ByteBuffer readAsset(String path) {
        InputStream in = null;
        try {
            in = prefsContext.getAssets().open(path);
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] chunk = new byte[16384];
            int read;
            while ((read = in.read(chunk)) > 0) {
                out.write(chunk, 0, read);
            }
            byte[] all = out.toByteArray();
            ByteBuffer buffer = ByteBuffer.allocateDirect(all.length);
            buffer.put(all);
            buffer.rewind();
            return buffer;
        } catch (IOException | OutOfMemoryError e) {
            LimeLog.warning("Asset " + path + " failed: " + e);
            return null;
        } finally {
            XrPanels.closeQuietly(in);
        }
    }

    // Moves the pointer before any press, so a click lands where the user is
    // pointing rather than where they pointed last frame
    private void dispatchInput() {
        // The screen placement and the environment grid are ours either way,
        // only the host events need somewhere to go
        if (inputListener != null) {
            if (inputState[IN_HIT] != 0.0f) {
                // The screen shows the crop, the host's mouse lives on the
                // whole frame
                XrCrop.mapPoint(cropNow, inputState[IN_U], inputState[IN_V], pointerOnFrame);
                inputListener.onVrPointerMove(pointerOnFrame[0], pointerOnFrame[1]);
            }
            // Head aim's turn and the pointer's nudges while it is on, as one
            // relative move. The native side never sets a hit then.
            int dx = (int)inputState[IN_MOUSE_DX];
            int dy = (int)inputState[IN_MOUSE_DY];
            if (dx != 0 || dy != 0) {
                inputListener.onVrMouseMove(dx, dy);
            }

            int buttons = (int)inputState[IN_BUTTONS];
            int changed = buttons ^ heldButtons;
            if (changed != 0) {
                for (int i = 0; i < 3; i++) {
                    int mask = 1 << i;
                    if ((changed & mask) != 0) {
                        inputListener.onVrButton(i, (buttons & mask) != 0);
                    }
                }
                heldButtons = buttons;
            }

            int clicks = (int)inputState[IN_SCROLL];
            if (clicks != 0) {
                inputListener.onVrScroll(clicks);
            }

            dispatchPad();

            // Every real code is 8 or more, so anything at zero or above is a
            // key rather than the sentinel. It goes before the modifiers are
            // let go of, since it was typed with them held. While the report
            // sheet is up the keys are its own, below.
            int key = (int)inputState[IN_KEY];
            if (key >= 0 && inputState[IN_REPORT_ZONE] < 0.0f) {
                inputListener.onVrKey(key, (int)inputState[IN_KEY_MODS]);
            }
            // Into the report sheet the modifiers only choose the character
            int mods = inputState[IN_REPORT_ZONE] < 0.0f ? (int)inputState[IN_KB_MODS] : 0;
            if (mods != heldKbMods) {
                heldKbMods = mods;
                inputListener.onVrModifiers(mods);
            }

            // Cleared here as well as being written once natively, so a frame
            // that lands while the activity is on its way out cannot ask twice
            if (inputState[IN_EXIT] != 0.0f) {
                inputState[IN_EXIT] = 0.0f;
                inputListener.onVrExit();
            }
        }

        // The report sheet's fields take the keys while it is up, and nothing
        // typed there reaches the host. What was typed stays out of the log.
        int reportKey = (int)inputState[IN_KEY];
        if (reportKey >= 0 && inputState[IN_REPORT_ZONE] >= 0.0f
                && reportForm.type(VrKeyLayout.of(kbStateLayout()).charFor(reportKey,
                        (int)inputState[IN_KEY_MODS]))) {
            LimeLog.info("Report sheet: " + reportForm.note().length() + " characters in the note, "
                    + reportForm.address().length() + " in the address, the keys on the "
                    + (reportForm.focus() == REPORT_ZONE_NOTE ? "note" : "address")
                    + (reportForm.canSend() ? ", ready to send" : ""));
        }

        // A 3d room forces the picture onto its wall, so what comes back while
        // one is on is the wall's placement rather than the user's. Writing it
        // would lose where they had the screen in every other environment.
        if (inputState[IN_POSE_DIRTY] != 0.0f && !EnvironmentIds.isRoomCell(environmentChoice)) {
            saveScreenPose();
        }
        // The keyboard's placement, on the picture or free, once a grab,
        // the corner or the pin has changed it
        if (inputState[IN_KB_PLACE_DIRTY] != 0.0f && prefsContext != null) {
            float[] place = Arrays.copyOfRange(inputState, IN_KB_PLACE,
                    IN_KB_PLACE + KB_PLACE_VALUES);
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putString(KbPlacePrefs.PREF, KbPlacePrefs.format(place)).apply();
            FileLog.event("keyboard placement saved, " + (KbPlacePrefs.isFree(place)
                    ? "free" : "on the picture"));
        }
        // Round 9: the settings panel's and the stats' placement, the same way
        int panelsDirty = (int)inputState[IN_PANEL_PLACE_DIRTY];
        if (panelsDirty != 0 && prefsContext != null) {
            SharedPreferences.Editor e = PreferenceManager.getDefaultSharedPreferences(prefsContext)
                    .edit();
            for (int p = 0; p < 2; p++) {
                if ((panelsDirty & (1 << p)) == 0) {
                    continue;
                }
                float[] place = Arrays.copyOfRange(inputState, IN_PANEL_PLACE + p * KB_PLACE_VALUES,
                        IN_PANEL_PLACE + (p + 1) * KB_PLACE_VALUES);
                e.putString(panelPlaceKey(p), KbPlacePrefs.format(place));
                FileLog.event((p == 0 ? "settings panel" : "stats") + " placement saved, "
                        + (KbPlacePrefs.isFree(place) ? "free" : "on the picture"));
            }
            e.apply();
        }
        updateHelp();

        int pick = (int)inputState[IN_PICKER_PICK];
        if (pick >= 0) {
            chooseEnvironment(pick);
        }

        // "Don't show this again" on the hand lock hint, kept for every
        // session after this one
        if (inputState[IN_HINT] != 0.0f && prefsContext != null) {
            PreferenceConfiguration.markHandLockHintSeen(
                    PreferenceManager.getDefaultSharedPreferences(prefsContext));
            FileLog.event("hand lock hint put away for good");
        }

        int setting = (int)inputState[IN_SETTING];
        if (setting >= 0) {
            applySetting(setting, (int)inputState[IN_SETTING_VALUE],
                    (int)inputState[IN_SETTING_ROOM]);
        }
    }

    // The session leaving after its first focus and coming back, told to the
    // activity once each way. Frame loop only.
    private void trackPresence() {
        int presence = nativeGetPresence(nativeCtx);
        SessionListener listener = sessionListener;
        if (presence == PRESENCE_AWAY && !sessionAway) {
            sessionAway = true;
            LimeLog.info("VR session stopped after its first focus");
            if (listener != null) {
                listener.onVrSessionAway();
            }
        }
        else if (presence == PRESENCE_FOCUSED && sessionAway) {
            sessionAway = false;
            LimeLog.info("VR session focused again");
            if (listener != null) {
                listener.onVrSessionBack();
            }
        }
    }

    // The pad plugged in, its state each time it changes, and the pad taken
    // out, in that order, and only on a change, since the native side fills
    // the slots every frame
    private void dispatchPad() {
        boolean plugged = inputState[IN_PAD] != 0.0f;
        if (plugged && !padPlugged) {
            padPlugged = true;
            inputListener.onVrGamepadPlugged(true);
            // Nothing sent yet, so the first state always goes
            Arrays.fill(padSent, Integer.MIN_VALUE);
        }
        if (!plugged) {
            unplugPad();
            return;
        }
        boolean changed = false;
        for (int i = 0; i < padSent.length; i++) {
            int value = (int)inputState[IN_PAD_BUTTONS + i];
            if (value != padSent[i]) {
                padSent[i] = value;
                changed = true;
            }
        }
        if (changed) {
            inputListener.onVrGamepadState(padSent[0], padSent[1], padSent[2], padSent[3],
                    padSent[4], padSent[5], padSent[6]);
        }
    }

    // The pad out, if it was in. Frame loop only.
    private void unplugPad() {
        if (padPlugged) {
            padPlugged = false;
            if (inputListener != null) {
                inputListener.onVrGamepadPlugged(false);
            }
        }
    }

    // The report sheet coming up, a field taking the keys and Send, then the
    // sheet drawn again when what it shows has changed, and Send's readiness
    // handed down when it has. Cancel needs nothing: the next opening starts
    // the note afresh.
    private void updateReport() {
        int event = (int)inputState[IN_REPORT];
        int zone = (int)inputState[IN_REPORT_ZONE];
        if (event == REPORT_OPENED) {
            reportOpening++;
            reportForm.open(prefsContext != null ? PreferenceManager
                    .getDefaultSharedPreferences(prefsContext).getString(BugReport.EMAIL_PREF, "")
                    : "");
            reportDrawn = null;
            // Each opening starts with Send held on the native side
            reportSendHanded = false;
        }
        else if (event == REPORT_ZONE_NOTE || event == REPORT_ZONE_EMAIL) {
            reportForm.focus(event);
        }
        else if (event == REPORT_ZONE_SEND) {
            sendReport();
        }

        ReportDrawing drawn = pendingReport.getAndSet(null);
        if (drawn != null) {
            reportDrawing = false;
            if (drawn.opening == reportOpening && zone >= 0 && drawn.pixels != null) {
                nativeUploadReport(nativeCtx, drawn.pixels);
                reportDrawn = drawn.key;
                LimeLog.info("Report sheet drawn in " + drawn.ms + " ms, off the frame loop");
            }
        }
        if (zone < 0) {
            return;
        }

        boolean ready = reportForm.canSend();
        if (ready != reportSendHanded) {
            nativeSetReportSend(nativeCtx, ready);
            reportSendHanded = ready;
        }
        final int opening = reportOpening;
        final String note = reportForm.note();
        final String address = reportForm.address();
        final int focus = reportForm.focus();
        final boolean wrong = reportForm.addressWrong();
        final String key = opening + "|" + focus + "|" + zone + "|" + ready + "|" + wrong + "|"
                + note + "\u0000" + address;
        if (reportDrawing || key.equals(reportDrawn) || prefsContext == null) {
            return;
        }
        reportDrawing = true;
        final int hover = zone;
        final boolean sendable = ready;
        final Context context = prefsContext;
        Thread draw = new Thread() {
            @Override
            public void run() {
                long start = System.nanoTime();
                ByteBuffer pixels = null;
                try {
                    XrPanels.ReportSheet art = reportArt;
                    if (art == null) {
                        art = new XrPanels.ReportSheet(context);
                        reportArt = art;
                    }
                    pixels = art.draw(note, address, focus, hover, sendable, wrong);
                } catch (RuntimeException | OutOfMemoryError e) {
                    LimeLog.warning("Report sheet failed to draw: " + e);
                }
                pendingReport.set(new ReportDrawing(opening, key, pixels,
                        msPer(System.nanoTime() - start, 1)));
            }
        };
        draw.setName("Video - XR Report");
        draw.start();
    }

    // A drawing of the report sheet, waiting to go up
    private static final class ReportDrawing {
        final int opening;
        final String key;
        final ByteBuffer pixels;
        final String ms;

        ReportDrawing(int opening, String key, ByteBuffer pixels, String ms) {
            this.opening = opening;
            this.key = key;
            this.pixels = pixels;
            this.ms = ms;
        }
    }

    // Send was pressed with a note that will do: the address is remembered
    // for next time, and the report is put together and posted on a thread of
    // its own while the stream carries on, saved only where it could not go.
    // The toast says how it went, and where it was saved.
    private void sendReport() {
        final Context context = prefsContext;
        final String note = reportForm.note();
        final String address = reportForm.address().trim();
        if (context == null || !BugReport.canSend(note, address)) {
            return;
        }
        PreferenceManager.getDefaultSharedPreferences(context).edit()
                .putString(BugReport.EMAIL_PREF, address).apply();
        final String session = "environment " + environmentName(environmentChoice)
                + ", 3d " + (stereoLive ? "on" : "off")
                + ", display " + Math.round(nativeGetDisplayRate(nativeCtx)) + " Hz";
        FileLog.event("report from the session: " + note.length() + " characters, "
                + (address.isEmpty() ? "no address" : "an address") + ", "
                + (BugReport.collectorConfigured() ? "sending" : "no collector, saving"));
        if (BugReport.collectorConfigured()) {
            showNotice(context.getString(R.string.bug_report_sending), null);
        }
        Thread send = new Thread() {
            @Override
            public void run() {
                BugReport.Outcome outcome = BugReport.send(context, note, address, session);
                FileLog.event("report " + outcome.result.name().toLowerCase(Locale.ROOT)
                        + (outcome.path != null ? " at " + outcome.path : "")
                        + (outcome.detail != null ? ": " + outcome.detail : ""));
                // The reason on the first line, the path it was saved at under it
                String where = BugReport.shortPath(outcome.path);
                switch (outcome.result) {
                    case SENT:
                        showNotice(context.getString(R.string.bug_report_sent), null);
                        break;
                    case NOT_SENT:
                        showNotice(context.getString(R.string.bug_report_not_sent_at), where, true);
                        break;
                    case BUSY:
                        showNotice(context.getString(R.string.bug_report_busy_at), where, true);
                        break;
                    case NO_COLLECTOR:
                        showNotice(context.getString(R.string.bug_report_no_collector_at), where,
                                true);
                        break;
                    default:
                        showNotice(context.getString(R.string.vr_report_not_written),
                                outcome.detail);
                        break;
                }
            }
        };
        send.setName("Video - XR Report send");
        send.start();
    }

    // The environment showing, as the report's session line names it
    private static String environmentName(int cell) {
        switch (cell) {
            case ENV_CELL_PASSTHROUGH: return "passthrough";
            case ENV_CELL_VOID: return "void";
            case ENV_CELL_HOME_THEATER: return "home theater";
            case ENV_CELL_GRAND_CINEMA: return "grand cinema";
            case ENV_CELL_SYNTHWAVE: return "synthwave";
            default: return "cell " + cell;
        }
    }

    // Redraws the values beside the Room or Picture tab's tracks when the
    // frame says one has moved, and hands the strip straight up, since this is
    // the thread with the GL context. The native side only shows a strip drawn
    // from the values in force, so a stale one never reaches the panel.
    private void updateCogReadout() {
        if (inputState[IN_READOUT] < 0.0f || cogReadout == null || cogTune == null) {
            return;
        }
        boolean changed = false;
        for (int i = 0; i < READOUT_VALUES; i++) {
            readoutWanted[i] = (int)inputState[IN_READOUT + i];
            changed |= readoutWanted[i] != readoutDrawn[i];
        }
        // Round 11: the Presets page says which built in set is in force,
        // worked out here from the stored values (again only when they move)
        int active = -1;
        if (readoutWanted[0] == READOUT_TUNE + TUNE_PAGE_PRESETS && prefConfig != null) {
            int hash = java.util.Arrays.hashCode(prefConfig.vrTune);
            if (hash != activePresetHash || activePreset < 0) {
                activePreset = TunePresets.active(prefConfig.vrTune);
                activePresetHash = hash;
            }
            active = activePreset;
        }
        changed |= active != activePresetDrawn;
        if (!changed) {
            return;
        }
        if (readoutWanted[0] >= READOUT_TUNE && readoutWanted[0] < READOUT_TUNE + COG_DIO_PAGES) {
            int[] art = readoutWanted;
            if (active >= 0) {
                // Drawn with the set in the first row's place; the native
                // side still matches the strip against its own values
                art = readoutWanted.clone();
                art[2] = active;
            }
            nativeUploadCogTune(nativeCtx, cogTune.draw(art), readoutWanted);
        }
        else {
            nativeUploadCogReadout(nativeCtx, cogReadout.draw(readoutWanted), readoutWanted);
        }
        System.arraycopy(readoutWanted, 0, readoutDrawn, 0, READOUT_VALUES);
        activePresetDrawn = active;
    }

    // Redraws the display tab's marks when the frame says one has moved, and
    // hands the strip straight up, since this is the thread with the GL context
    private void updateCogMarks() {
        if (inputState[IN_MARKS] < 0.0f || cogMarks == null) {
            return;
        }
        boolean changed = false;
        for (int i = 0; i < MARK_VALUES; i++) {
            marksWanted[i] = (int)inputState[IN_MARKS + i];
            changed |= marksWanted[i] != marksDrawn[i];
        }
        if (changed) {
            nativeUploadCogMarks(nativeCtx, cogMarks.draw(marksWanted));
            System.arraycopy(marksWanted, 0, marksDrawn, 0, MARK_VALUES);
        }
    }

    // Draws the keyboard sheet showing again when the modifiers lit on the
    // keyboard are not the ones it was drawn with. A sheet took up to 44 ms to
    // draw on a Quest 2 while the code was cold, a few frames, so it is drawn
    // on a thread of its own and goes up from here, the thread with the GL
    // context, once it is done. A press changes them, so this is once a press
    // at most.
    private void updateKeyboardSheet() {
        KbSheet drawn = pendingKbSheet.getAndSet(null);
        if (drawn != null) {
            nativeUploadKeyboardSheet(nativeCtx, drawn.state, drawn.pixels);
            kbSheetMods[drawn.state] = drawn.mods;
            kbSheetLocks[drawn.state] = drawn.locks;
            kbSheetDrawing = false;
            LimeLog.info("Keyboard sheet " + drawn.state + " drawn with modifiers " + drawn.mods
                    + " locked " + drawn.locks
                    + " in " + drawn.ms + " ms, off the frame loop");
        }
        final int sheet = (int)inputState[IN_KB_SHEET];
        final XrPanels art = panels;
        if (sheet >= 0 && sheet < KB_STATE_COUNT && sheet != kbStateSaved) {
            // The layout and numpad as left are where the next session starts
            if (kbStateSaved >= 0) {
                PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                        .putInt(KB_STATE_PREF, sheet).apply();
            }
            kbStateSaved = sheet;
        }
        if (!kbArtUp || kbSheetDrawing || art == null || sheet < 0 || sheet >= KB_STATE_COUNT) {
            return;
        }
        final int mods = (int)inputState[IN_KB_MODS];
        final int locks = (int)inputState[IN_KB_LOCKS];
        if (mods == kbSheetMods[sheet] && locks == kbSheetLocks[sheet]) {
            return;
        }
        kbSheetDrawing = true;
        Thread draw = new Thread() {
            @Override
            public void run() {
                long start = System.nanoTime();
                ByteBuffer pixels = null;
                try {
                    pixels = art.buildKeyboardSheet(sheet, mods, locks);
                } catch (RuntimeException | OutOfMemoryError e) {
                    // The sheet stays as it was rather than the keyboard
                    // waiting on a drawing that will never come
                    LimeLog.warning("Keyboard sheet " + sheet + " failed to draw: " + e);
                }
                pendingKbSheet.set(new KbSheet(sheet, mods, locks, pixels,
                        msPer(System.nanoTime() - start, 1)));
            }
        };
        draw.setName("Video - XR Keyboard");
        draw.start();
    }

    // A keyboard sheet drawn off the frame loop, waiting to go up
    private static final class KbSheet {
        final int state;
        final int mods;
        final int locks;
        final ByteBuffer pixels;
        final String ms;

        KbSheet(int state, int mods, int locks, ByteBuffer pixels, String ms) {
            this.state = state;
            this.mods = mods;
            this.locks = locks;
            this.pixels = pixels;
            this.ms = ms;
        }
    }

    // The keyboard's state to start the session in: as it was left, or the
    // layout of the language the headset speaks with the numpad put away
    private int keyboardStartState() {
        int state = PreferenceManager.getDefaultSharedPreferences(prefsContext)
                .getInt(KB_STATE_PREF, -1);
        if (state < 0 || state >= KB_STATE_COUNT) {
            state = VrKeyLayout.defaultFor(Locale.getDefault()) * 2;
        }
        return state;
    }

    /**
     * What a key from the keyboard writes in the layout it shows, for a
     * source with no host to type on, the Quest capture's passthrough:
     * Backspace, Tab and Enter as their control codes, 0 for a key that
     * writes nothing. From the input listener's thread.
     */
    public char charForKey(int code, int mods) {
        return VrKeyLayout.of(kbStateLayout()).charFor(code, mods);
    }

    // The layout showing on the keyboard, or the one it last showed
    private int kbStateLayout() {
        int sheet = (int)inputState[IN_KB_SHEET];
        if (sheet < 0) {
            sheet = kbStateSaved;
        }
        return sheet >= 0 ? sheet / 2 : VrKeyLayout.defaultFor(Locale.getDefault());
    }

    // Keeps the clock line over the settings panel up to the minute while the
    // panel is up, and draws it as it comes up if the minute moved while it
    // was down
    private void updateCogClock() {
        XrClock now = clock;
        if (inputState[IN_COG_OPEN] == 0.0f || now == null || cogClock == null) {
            return;
        }
        String line = now.line(System.currentTimeMillis());
        if (!line.equals(cogClockDrawn)) {
            nativeUploadCogClock(nativeCtx, cogClock.draw(line));
            cogClockDrawn = line;
        }
    }

    // Keeps the click's track fed every frame and ticks for a press, while the
    // setting is on. Switched on part way, the track is built off the frame
    // loop and used from the frame it is ready.
    private void updateClickSound(PreferenceConfiguration prefs) {
        XrClickSound click = clickSound;
        if (click == null) {
            if (!prefs.vrClickSound) {
                return;
            }
            synchronized (clickLock) {
                if (clickSoundStarting) {
                    return;
                }
                clickSoundStarting = true;
            }
            Thread starter = new Thread() {
                @Override
                public void run() {
                    startClickSound();
                }
            };
            starter.setName("Video - XR Click");
            starter.start();
            return;
        }
        click.feed();
        if (inputState[IN_CLICK] != 0.0f && prefs.vrClickSound) {
            click.click();
        }
    }

    // Off the frame loop, once: the track talks to the audio system as it is
    // built. A session already over by the time it is ready lets it go.
    private void startClickSound() {
        // The track's non blocking write arrived in M
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.M) {
            return;
        }
        XrClickSound click = XrClickSound.start();
        if (click == null) {
            return;
        }
        synchronized (clickLock) {
            if (!clickSessionOver) {
                clickSound = click;
                return;
            }
        }
        click.release();
    }

    // Queues the notices raised on this side since the last frame, then draws
    // whichever notice the frame says has just gone up and hands it straight
    // up, since this is the thread with the GL context
    private void updateToast() {
        NoticeWords notice;
        while ((notice = pendingNotices.poll()) != null) {
            int slot = noticeSlot;
            noticeSlot = (noticeSlot + 1) % TOAST_TEXT_SLOTS;
            noticeTexts[slot] = notice;
            nativePushNotice(nativeCtx, TOAST_TEXT, slot);
        }
        int kind = (int)inputState[IN_TOAST];
        if (kind < 0 || toast == null || prefsContext == null) {
            return;
        }
        int arg = (int)inputState[IN_TOAST_ARG];
        String text;
        String more = null;
        boolean path = false;
        switch (kind) {
            case TOAST_RATE:
                text = prefsContext.getString(R.string.vr_toast_rate, arg);
                break;
            case TOAST_HANDS_LOCKED:
                text = prefsContext.getString(R.string.vr_toast_hands_locked);
                break;
            case TOAST_HANDS_UNLOCKED:
                text = prefsContext.getString(R.string.vr_toast_hands_unlocked);
                break;
            case TOAST_3D_OFF:
                text = prefsContext.getString(R.string.vr_toast_3d_off);
                break;
            case TOAST_3D_ON:
                text = prefsContext.getString(R.string.vr_toast_3d_on);
                break;
            case TOAST_HEAD_AIM_OFF:
                text = prefsContext.getString(R.string.vr_toast_head_aim_off);
                break;
            case TOAST_HEAD_AIM_ON:
                text = prefsContext.getString(R.string.vr_toast_head_aim_on);
                more = prefsContext.getString(R.string.vr_toast_head_aim_on_more);
                break;
            case TOAST_GAMEPAD_MODE:
                // With the way back, which is the shortcut chosen
                text = prefsContext.getString(R.string.vr_toast_gamepad_mode);
                more = prefsContext.getString(XrPanels.gamepadBackText(
                        prefConfig != null ? prefConfig.vrGamepadToggle : PAD_SHORTCUT_MENU_GRIP));
                break;
            case TOAST_POINTER_MODE:
                text = prefsContext.getString(R.string.vr_toast_pointer_mode);
                break;
            case TOAST_KB_TETHERED:
                text = prefsContext.getString(R.string.vr_toast_kb_tethered);
                more = prefsContext.getString(R.string.vr_toast_kb_more);
                break;
            case TOAST_KB_FREE:
                text = prefsContext.getString(R.string.vr_toast_kb_free);
                more = prefsContext.getString(R.string.vr_toast_kb_more);
                break;
            case TOAST_ALL_BACK:
                text = prefsContext.getString(R.string.vr_toast_all_back);
                break;
            case TOAST_TEXT:
                NoticeWords words = arg >= 0 && arg < TOAST_TEXT_SLOTS ? noticeTexts[arg] : null;
                if (words == null) {
                    return;
                }
                text = words.text;
                more = words.more;
                path = words.path;
                break;
            default:
                return;
        }
        nativeUploadToast(nativeCtx, toast.draw(text, more, path), kind, arg);
    }

    /**
     * A row on one of the panel's tabs was pressed or let go of. The native
     * side has already applied it to the running session, this end only has
     * to make it stick and tell whatever else in the app cares. A room's own
     * values go under the id of the room they were set in, which roomCell
     * names.
     */
    private void applySetting(int setting, int value, int roomCell) {
        if (prefsContext == null) {
            return;
        }

        if (setting == SETTING_ROOM_BRIGHTNESS || setting == SETTING_ROOM_GLOW
                || setting == SETTING_ROOM_LIGHT_LEVEL || setting == SETTING_ROOM_SCREEN) {
            applyRoomSetting(setting, value, EnvironmentIds.idForCell(roomCell));
        }
        else if (setting == SETTING_SHARPEN) {
            String choice = value == 2 ? "quality" : (value == 1 ? "normal" : "off");
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putString(PreferenceConfiguration.VR_SHARPENING_PREF_STRING, choice)
                    .apply();
        }
        else if (setting == SETTING_SUPERSAMPLE) {
            String choice = value == 2 ? "quality" : (value == 1 ? "normal" : "off");
            if (prefConfig != null) {
                prefConfig.vrSupersampling = value;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putString(PreferenceConfiguration.VR_SUPERSAMPLING_PREF_STRING, choice)
                    .apply();
        }
        else if (setting == SETTING_STATS) {
            boolean on = value != 0;
            // The decoder reads this off the same configuration object every
            // time it is about to report, so stats stop or resume at the next
            // one second window with nothing to restart
            if (prefConfig != null) {
                prefConfig.enablePerfOverlay = on;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putBoolean(PreferenceConfiguration.ENABLE_PERF_OVERLAY_STRING, on)
                    .apply();
        }
        else if (setting == SETTING_AMBILIGHT) {
            boolean on = value != 0;
            if (prefConfig != null) {
                prefConfig.vrAmbilight = on;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putBoolean(PreferenceConfiguration.VR_AMBILIGHT_PREF_STRING, on)
                    .apply();
        }
        else if (setting == SETTING_ROOM_LIGHT) {
            boolean on = value != 0;
            if (prefConfig != null) {
                prefConfig.vrRoomLight = on;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putBoolean(PreferenceConfiguration.VR_ROOM_LIGHT_PREF_STRING, on)
                    .apply();
        }
        else if (setting == SETTING_HEAD_LOCK) {
            boolean on = value != 0;
            // The frame loop reads this off the same configuration object every
            // frame and passes it down, so the screen follows the head, or
            // stops following it, on the next one. A room ignores it either
            // way, which is why the row stays live in one rather than greying.
            if (prefConfig != null) {
                prefConfig.vrHeadLocked = on;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putBoolean(PreferenceConfiguration.VR_HEAD_LOCKED_PREF_STRING, on)
                    .apply();
        }
        else if (setting == SETTING_POINTER_SLEEP) {
            boolean on = value != 0;
            if (prefConfig != null) {
                prefConfig.vrPointerSleep = on;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putBoolean(PreferenceConfiguration.VR_POINTER_SLEEP_PREF_STRING, on)
                    .apply();
            FileLog.event("pointer sleep " + (on ? "on" : "off") + " saved");
        }
        else if (setting == SETTING_CLICK_SOUND) {
            boolean on = value != 0;
            // The frame loop reads this off the same configuration object
            if (prefConfig != null) {
                prefConfig.vrClickSound = on;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putBoolean(PreferenceConfiguration.VR_CLICK_SOUND_PREF_STRING, on)
                    .apply();
            FileLog.event("click sound " + (on ? "on" : "off") + " saved");
        }
        else if (setting == SETTING_CONTROLLER_MODEL) {
            boolean on = value != 0;
            if (prefConfig != null) {
                prefConfig.vrControllerModel = on;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putBoolean(PreferenceConfiguration.VR_CONTROLLER_MODEL_PREF_STRING, on)
                    .apply();
            FileLog.event("controller model " + (on ? "on" : "off") + " saved");
        }
        else if (setting == SETTING_HEAD_AIM_SENSITIVITY) {
            // The native side already turns at it; this is for next time
            if (prefConfig != null) {
                prefConfig.vrHeadAimSensitivity = value;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putInt(PreferenceConfiguration.VR_HEAD_AIM_SENSITIVITY_PREF_STRING, value)
                    .apply();
            FileLog.event("head aim sensitivity " + value + " saved");
        }
        else if (setting == SETTING_HEAD_AIM_DEADZONE) {
            if (prefConfig != null) {
                prefConfig.vrHeadAimDeadZone = value;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putInt(PreferenceConfiguration.VR_HEAD_AIM_DEADZONE_PREF_STRING, value)
                    .apply();
            FileLog.event("head aim dead zone " + value + " saved");
        }
        else if (setting == SETTING_AMBI_LEVEL) {
            if (prefConfig != null) {
                prefConfig.vrAmbilightLevel = value;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putInt(PreferenceConfiguration.VR_AMBILIGHT_LEVEL_PREF_STRING, value)
                    .apply();
        }
        else if (setting == SETTING_SEPARATION) {
            // The frame loop read its copy once and keeps passing that stale
            // one down, but the native panel value overrides it for the rest of
            // the session, so this write is only for next time
            if (prefConfig != null) {
                prefConfig.vrStereoSeparation = value;
            }
            SharedPreferences saved = PreferenceManager.getDefaultSharedPreferences(prefsContext);
            saved.edit().putInt(PreferenceConfiguration.VR_SEPARATION_PREF_STRING, value).apply();
            FileLog.event("separation " + value + " saved, the preference holds "
                    + saved.getInt(PreferenceConfiguration.VR_SEPARATION_PREF_STRING, -1)
                    + ", preset " + PreferenceConfiguration.presetLabel(value,
                            prefConfig != null ? prefConfig.vrDepthModel : null));
        }
        else if (setting == SETTING_CONVERGENCE) {
            if (prefConfig != null) {
                prefConfig.vrConvergence = value;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putInt(PreferenceConfiguration.VR_CONVERGENCE_PREF_STRING, value)
                    .apply();
        }
        else if (setting == SETTING_RESET_3D) {
            // Both at once, since the reset button moved both, and back to
            // nothing stored rather than to numbers: nothing stored is the
            // running model's own pair, so a later change of model moves it
            // along with the model the way it would have had it never been
            // touched
            String model = prefConfig != null ? prefConfig.vrDepthModel : null;
            if (prefConfig != null) {
                prefConfig.vrStereoSeparation = PreferenceConfiguration.defaultSeparation(model);
                prefConfig.vrConvergence = PreferenceConfiguration.defaultConvergence(model);
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .remove(PreferenceConfiguration.VR_SEPARATION_PREF_STRING)
                    .remove(PreferenceConfiguration.VR_CONVERGENCE_PREF_STRING)
                    .apply();
            FileLog.event("3d pair back to the model's own "
                    + PreferenceConfiguration.defaultPairLabel(model));
        }
        else if (pictureRow(setting) >= 0) {
            // The grade is already live on the native side, and this is the
            // same configuration object the session started from, so only the
            // preference has to be written
            int row = pictureRow(setting);
            int units = PreferenceConfiguration.clampPicture(row, value);
            if (prefConfig != null) {
                prefConfig.vrPicture[row] = units;
            }
            String key = PreferenceConfiguration.pictureKey(row);
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putInt(key, units)
                    .apply();
            FileLog.event("picture setting " + key + " = " + units + " saved");
        }
        else if (setting == SETTING_DEPTH_DETAIL) {
            setDetailChoice(value);
        }
        else if (setting == SETTING_DEPTH_RATE) {
            setRateChoice(value);
        }
        else if (setting == SETTING_HOLE_FILL) {
            // Already in force natively; stored here for the next session
            int fill = value >= 0 && value < HOLE_FILL_COUNT ? value : HOLE_FILL_OFF;
            holeFill = fill;
            if (prefConfig != null) {
                prefConfig.vrHoleFill = fill;
                prefConfig.vrTune[TUNE_HOLES] = fill;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putString(PreferenceConfiguration.VR_HOLE_FILL_PREF_STRING,
                            HoleFill.value(fill))
                    .apply();
            FileLog.event("hole fill " + HoleFill.name(fill) + " saved");
            if (fill == HOLE_FILL_NET) {
                if (prefConfig != null && prefConfig.vrDepthMode == DEPTH_MODE_MODEL) {
                    startNetThread();
                }
                showNotice("Inpaint net " + netShort + " short at " + InpaintNet.rateName(netRate),
                        netWarning != null ? netWarning + ", running it anyway" : null);
            }
        }
        else if (setting == SETTING_NET_FILL) {
            setNetCell(value);
        }
        else if (setting == SETTING_DIORAMA) {
            setDioramaCell(value);
        }
        else if (setting == SETTING_TUNE || setting == SETTING_TUNE_AB) {
            setTuneValue(value, setting == SETTING_TUNE_AB);
        }
        else if (setting == SETTING_TUNE_PRESET) {
            applyPreset(value);
        }
        else if (setting == SETTING_RESET_PAGE) {
            resetPage(value, roomCell);
        }
        else if (setting == SETTING_STEREO_BUTTON) {
            // Off, 3D or Dio from the bar: the view is stored, the switch
            // stays this session's
            if (value != STEREO_BUTTON_OFF && prefConfig != null) {
                setTuneValue(TUNE_VIEW * TUNE_PACK + (value == STEREO_BUTTON_DIO ? VIEW_DIORAMA
                        : value == STEREO_BUTTON_REAL ? VIEW_REAL : VIEW_SCREEN)
                        + TUNE_PACK / 2, false);
            }
        }
        else if (setting == SETTING_CROP_MODE) {
            int mode = value >= 0 && value < CROP_MODE_COUNT ? value : XrCrop.OFF;
            cropMode = mode;
            if (prefConfig != null) {
                prefConfig.vrCropMode = mode;
            }
            PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                    .putString(PreferenceConfiguration.VR_CROP_PREF_STRING, XrCrop.value(mode))
                    .apply();
            if (mode == XrCrop.AUTO && barDetector != null) {
                // Starts from the whole frame and finds the bars again
                barDetector.reset();
                barsLastNs = 0;
            }
            applyCrop("the 3D tab");
            FileLog.event("picture crop " + XrCrop.name(mode) + " saved");
        }
        else if (setting == SETTING_RESET_PICTURE) {
            // Back to nothing stored, which reads as the picture as streamed,
            // and which the 2d seekbars show as their defaults
            SharedPreferences.Editor editor =
                    PreferenceManager.getDefaultSharedPreferences(prefsContext).edit();
            for (int row = 0; row < PICTURE_VALUES; row++) {
                if (prefConfig != null) {
                    prefConfig.vrPicture[row] = PreferenceConfiguration.pictureDefault(row);
                }
                editor.remove(PreferenceConfiguration.pictureKey(row));
            }
            editor.apply();
            FileLog.event("picture back to the picture as streamed");
        }
    }

    // Which picture row a setting id writes, or -1 for any other setting
    private static int pictureRow(int setting) {
        switch (setting) {
            case SETTING_PICTURE_BRIGHTNESS: return PICTURE_BRIGHTNESS;
            case SETTING_PICTURE_CONTRAST: return PICTURE_CONTRAST;
            case SETTING_PICTURE_GAMMA: return PICTURE_GAMMA;
            case SETTING_PICTURE_SATURATION: return PICTURE_SATURATION;
            default: return -1;
        }
    }

    // One room's own value, under that room's key, with a line in the log so
    // a report says what each room was left at
    private void applyRoomSetting(int setting, int value, int roomId) {
        if (!PreferenceConfiguration.isRoomEnvironment(roomId)) {
            return;
        }
        SharedPreferences.Editor editor =
                PreferenceManager.getDefaultSharedPreferences(prefsContext).edit();
        String key;
        if (setting == SETTING_ROOM_GLOW) {
            key = PreferenceConfiguration.roomGlowKey(roomId);
            editor.putBoolean(key, value != 0);
        }
        else {
            if (setting == SETTING_ROOM_BRIGHTNESS) {
                key = PreferenceConfiguration.roomBrightnessKey(roomId);
            }
            else if (setting == SETTING_ROOM_LIGHT_LEVEL) {
                key = PreferenceConfiguration.roomLightKey(roomId);
            }
            else {
                key = PreferenceConfiguration.roomScreenKey(roomId);
                value = PreferenceConfiguration.clampRoomScreen(roomId, value);
            }
            editor.putInt(key, value);
        }
        editor.apply();
        FileLog.event("room setting " + key + " = "
                + (setting == SETTING_ROOM_GLOW ? String.valueOf(value != 0) : value) + " saved");
    }

    // Written once when a grab ends, so the screen is where it was left next
    // time. Cleared by the reset in settings.
    private void saveScreenPose() {
        if (prefsContext == null) {
            return;
        }

        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < POSE_VALUES; i++) {
            if (i > 0) {
                sb.append(',');
            }
            sb.append(inputState[IN_POSE + i]);
        }

        PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                .putString(PreferenceConfiguration.VR_SCREEN_POSE_PREF_STRING, sb.toString())
                .apply();
    }

    private void restoreKbPlace() {
        float[] place = KbPlacePrefs.parse(PreferenceManager.getDefaultSharedPreferences(
                prefsContext).getString(KbPlacePrefs.PREF, null));
        if (place != null) {
            nativeSetKbPlace(nativeCtx, place);
        }
        // Round 9: the settings panel and the stats
        for (int p = 0; p < 2; p++) {
            float[] panel = KbPlacePrefs.parse(PreferenceManager.getDefaultSharedPreferences(
                    prefsContext).getString(panelPlaceKey(p), null));
            if (panel != null) {
                nativeSetPanelPlace(nativeCtx, p, panel);
            }
        }
        // Round 9: the eye buffers, Panel 1:1 by default on a Quest 3
        SharedPreferences prefs = PreferenceManager.getDefaultSharedPreferences(prefsContext);
        String custom = prefs.getString(EyeRes.PREF_CUSTOM, "");
        EyeRes.Choice eye = EyeRes.parse(custom != null && !custom.trim().isEmpty() ? custom
                : prefs.getString(EyeRes.PREF, null), android.os.Build.MODEL);
        int[] panelSize = EyeRes.panelFor(android.os.Build.MODEL);
        nativeSetEyeRes(nativeCtx, eye.mode, eye.value, panelSize[0], panelSize[1]);
        FileLog.event("eye buffers: " + eye + ", panel of " + android.os.Build.MODEL + " "
                + panelSize[0] + "x" + panelSize[1]);
    }

    /** Where a panel's placement is stored (PANEL_ order: settings, stats). */
    static String panelPlaceKey(int panel) {
        return panel == 0 ? "vr_cog_place" : "vr_stats_place";
    }

    // Round 9's hover help: the sheet for the row the ray has stayed on,
    // drawn once per row and handed straight up on this, the GL thread
    private void updateHelp() {
        int id = (int)inputState[IN_HELP];
        if (id < 0 || id == helpDrawnId || prefsContext == null) {
            return;
        }
        XrHelp.Text text = XrHelp.forId(prefsContext, id, prefConfig != null
                ? prefConfig.vrTune : null);
        if (text == null) {
            helpDrawnId = id;
            if (!helpMissingSaid) {
                helpMissingSaid = true;
                FileLog.event("help: no text for id=" + id + " (" + XrHelp.key(id) + ")");
            }
            return;
        }
        if (helpSheet == null) {
            helpSheet = new XrHelp.Sheet();
        }
        nativeUploadHelp(nativeCtx, helpSheet.draw(text), id);
        helpDrawnId = id;
        if (!helpDrawnSaid) {
            helpDrawnSaid = true;
            FileLog.event("help sheet drawn id=" + id + " (" + XrHelp.key(id) + ")");
        }
    }

    // Round 9: several of the Diorama tab's values at once (a preset, a
    // slot, a page's reset): each stored the way a track stores it, then the
    // whole set handed down so the native side and the 2d settings agree
    private void applyTuneValues(int[] values, String why) {
        if (prefConfig == null) {
            return;
        }
        for (int id = 0; id < TUNE_COUNT && id < values.length; id++) {
            int units = Tune.clamp(id, values[id]);
            if (units != prefConfig.vrTune[id]) {
                setTuneValue(id * TUNE_PACK + units + TUNE_PACK / 2, false);
            }
        }
        nativeSetTune(nativeCtx, prefConfig.vrTune);
        FileLog.event("diorama tab: " + why);
    }

    private void applyPreset(int value) {
        if (prefConfig == null || prefsContext == null) {
            return;
        }
        int row = value / 16;
        int cell = value % 16;
        SharedPreferences prefs = PreferenceManager.getDefaultSharedPreferences(prefsContext);
        if (row == COG_PRESET_ROW_BUILTIN && cell < TUNE_BUILTINS) {
            applyTuneValues(TunePresets.builtin(cell, prefConfig.vrTune),
                    "preset " + TunePresets.TITLES[cell]);
            showNotice(TunePresets.notice(row, cell, true), null);
        }
        else if (row == COG_PRESET_ROW_LOAD && cell < TUNE_SLOTS) {
            int[] slot = TunePresets.parse(prefs.getString(TunePresets.slotKey(cell), null));
            if (slot != null) {
                // The view stays the 3D tab's and the bar's
                slot[TUNE_VIEW] = prefConfig.vrTune[TUNE_VIEW];
                applyTuneValues(slot, "slot " + (cell + 1) + " loaded");
            }
            showNotice(TunePresets.notice(row, cell, slot != null), null);
        }
        else if (row == COG_PRESET_ROW_SAVE && cell < TUNE_SLOTS) {
            prefs.edit().putString(TunePresets.slotKey(cell),
                    TunePresets.format(prefConfig.vrTune)).apply();
            FileLog.event("diorama tab: values saved to slot " + (cell + 1));
            showNotice(TunePresets.notice(row, cell, true), null);
        }
    }

    // Round 9: a page's reset button. The native side has put the page in
    // force already; this stores it and, for the Diorama tab, hands the set
    // back down so the values shared with the 3D tab settle.
    private void resetPage(int face, int roomCell) {
        if (prefConfig == null || prefsContext == null) {
            return;
        }
        SharedPreferences.Editor e = PreferenceManager.getDefaultSharedPreferences(prefsContext)
                .edit();
        if (face == COG_TAB_DIORAMA || face > COG_TAB_COUNT) {
            int page = face == COG_TAB_DIORAMA ? 0 : face - COG_TAB_COUNT;
            int[] t = prefConfig.vrTune.clone();
            for (int id = 0; id < TUNE_COUNT; id++) {
                boolean onPage = page == TUNE_PAGE_PRESETS;
                for (int row = 0; !onPage && row < Tune.pageRows(page); row++) {
                    onPage = Tune.idAt(page, row) == id;
                }
                if (onPage && id != TUNE_VIEW) {
                    t[id] = Tune.def(id);
                }
            }
            applyTuneValues(t, page == TUNE_PAGE_PRESETS ? "every page back to its defaults"
                    : Tune.PAGES[page] + " back to its defaults");
            showNotice(page == TUNE_PAGE_PRESETS ? "Every page reset" : "Page reset", null);
            return;
        }
        if (face == COG_TAB_DISPLAY) {
            e.remove(PreferenceConfiguration.VR_SHARPENING_PREF_STRING)
                    .remove(PreferenceConfiguration.VR_SUPERSAMPLING_PREF_STRING)
                    .remove(PreferenceConfiguration.ENABLE_PERF_OVERLAY_STRING)
                    .remove(PreferenceConfiguration.VR_HEAD_LOCKED_PREF_STRING)
                    .remove(PreferenceConfiguration.VR_POINTER_SLEEP_PREF_STRING)
                    .remove(PreferenceConfiguration.VR_CLICK_SOUND_PREF_STRING)
                    .remove(PreferenceConfiguration.VR_CONTROLLER_MODEL_PREF_STRING)
                    .remove(PreferenceConfiguration.VR_AMBILIGHT_PREF_STRING)
                    .remove(PreferenceConfiguration.VR_AMBILIGHT_LEVEL_PREF_STRING)
                    .remove(PreferenceConfiguration.VR_ROOM_LIGHT_PREF_STRING)
                    .apply();
            prefConfig.enablePerfOverlay = false;
            prefConfig.vrHeadLocked = false;
            prefConfig.vrPointerSleep = true;
            prefConfig.vrClickSound = true;
            prefConfig.vrControllerModel = false;
            prefConfig.vrAmbilight = PreferenceConfiguration.DEFAULT_VR_AMBILIGHT;
            prefConfig.vrAmbilightLevel = PreferenceConfiguration.DEFAULT_VR_AMBILIGHT_LEVEL;
            prefConfig.vrRoomLight = PreferenceConfiguration.DEFAULT_VR_ROOM_LIGHT;
            prefConfig.vrSupersampling = 0;
            FileLog.event("display tab back to its defaults");
            showNotice("Display reset", null);
            return;
        }
        if (face == COG_TAB_COUNT) {
            int roomId = EnvironmentIds.idForCell(roomCell);
            if (PreferenceConfiguration.isRoomEnvironment(roomId)) {
                e.remove(PreferenceConfiguration.roomBrightnessKey(roomId))
                        .remove(PreferenceConfiguration.roomGlowKey(roomId))
                        .remove(PreferenceConfiguration.roomLightKey(roomId))
                        .remove(PreferenceConfiguration.roomScreenKey(roomId))
                        .remove(PreferenceConfiguration.VR_ROOM_LIGHT_PREF_STRING)
                        .apply();
                prefConfig.vrRoomLight = PreferenceConfiguration.DEFAULT_VR_ROOM_LIGHT;
                FileLog.event("room " + roomId + " back to how it was baked");
                showNotice("Room reset", null);
            }
        }
    }

    private void restoreScreenPose() {
        String saved = PreferenceManager.getDefaultSharedPreferences(prefsContext)
                .getString(PreferenceConfiguration.VR_SCREEN_POSE_PREF_STRING, null);
        if (saved == null) {
            return;
        }

        String[] parts = saved.split(",");
        // Anything saved before the settings panel existed is one value short,
        // and a missing curvature means nobody has chosen one
        if (parts.length < POSE_VALUES - 1) {
            return;
        }

        float[] pose = new float[POSE_VALUES];
        try {
            for (int i = 0; i < POSE_VALUES; i++) {
                pose[i] = i < parts.length ? Float.parseFloat(parts[i]) : -1.0f;
            }
        } catch (NumberFormatException e) {
            return;
        }

        nativeSetScreenPose(nativeCtx, pose);
    }

    /** Width over height of the picture as shown, the stream's less the crop. */
    private float shownAspect() {
        float[] c = cropNow;
        if (c == null || cropVideoW <= 0 || cropVideoH <= 0) {
            return cropVideoH > 0 ? cropVideoW / (float)cropVideoH : 0.0f;
        }
        return cropVideoW * (1.0f - c[0] - c[2]) / (cropVideoH * (1.0f - c[1] - c[3]));
    }

    /**
     * Works out the crop the mode gives and hands it to the renderer, which
     * shapes the screen to it and runs the depth model on it alone. Frame
     * loop only.
     */
    private void applyCrop(String from) {
        float[] auto = barDetector != null && cropMode == XrCrop.AUTO ? barDetector.bars() : null;
        float[] crop = XrCrop.forMode(cropMode, cropVideoW, cropVideoH, cropCustom, auto);
        float[] was = cropNow;
        cropNow = crop;
        nativeSetCrop(nativeCtx, crop[0], crop[1], crop[2], crop[3]);
        if (!java.util.Arrays.equals(was, crop)) {
            LimeLog.info("Picture crop " + XrCrop.name(cropMode) + " from " + from + ": "
                    + XrCrop.describe(crop));
        }
    }

    /**
     * With the crop on Auto, the uncropped sample taken last time goes to the
     * bar detector and the next one is asked for, every BARS_EVERY_NS. Frame
     * loop, with a new frame latched.
     */
    private void sampleBars() {
        if (cropMode != XrCrop.AUTO || barDetector == null) {
            return;
        }
        long now = System.nanoTime();
        if (barsLastNs != 0 && now - barsLastNs < BARS_EVERY_NS) {
            return;
        }
        barsLastNs = now;
        if (barsBuffer == null) {
            barsBuffer = ByteBuffer.allocateDirect(BARS_W * BARS_H * 4);
        }
        barsBuffer.clear();
        if (nativeSampleBars(nativeCtx, texMatrix, barsBuffer)) {
            barsBuffer.rewind();
            if (barDetector.feed(barsBuffer)) {
                applyCrop("the bar detector");
            }
        }
    }

    /**
     * A detail picked on the 3D tab: Auto, a preset short side, or a step of
     * 32 down or up from the side running. A side runs from the next capture
     * on, never refused, with a notice when it ended the app before or is
     * above what has run here; Auto hands the side running to a fresh
     * governor. Stored for the next session too: a preset or Auto in the
     * list, any other side in the number field. Frame loop only.
     */
    private void setDetailChoice(int cell) {
        int choice = DepthDetail.choiceForCell(cell, detailRunning);
        if (choice < 0) {
            return;
        }
        detailChoice = choice;
        if (prefConfig != null) {
            prefConfig.vrDepthDetail = choice;
        }
        boolean listed = DepthDetail.cellFor(choice) >= 0;
        PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                .putString(PreferenceConfiguration.VR_DEPTH_DETAIL_PREF_STRING,
                        listed ? DepthDetail.value(choice) : DepthDetail.value(DepthDetail.AUTO))
                .putString(PreferenceConfiguration.VR_DEPTH_SHORT_PREF_STRING,
                        listed ? "" : Integer.toString(choice))
                .apply();
        nativeSetDetailAndCrop(nativeCtx, DepthDetail.cellFor(choice), detailSteps, cropMode);
        if (!detailSteps) {
            return;
        }
        if (!DepthDetail.isAuto(choice)) {
            detailRunning = choice;
        }
        else {
            detailGovernor = new DepthDetailGovernor(DepthDetail.nearestStep(detailRunning));
            detailGovernor.capAt(DepthDetailGuard.highestAllowed(detailBroken),
                    System.nanoTime() / 1000000L);
            detailRunning = DepthDetail.side(detailGovernor.detail());
            detailWindowNs = 0;
        }
        DepthSize next = DepthInput.next(captureSize, detailRunning, shownAspect());
        String warning = DepthDetailGuard.warning(detailRunning, detailBroken, stableSide);
        sideWarning = warning;
        showNotice("Depth input " + next + (DepthDetail.isAuto(choice) ? " (auto)" : ""),
                warning != null ? warning + ", running it anyway" : null);
        FileLog.event("depth detail " + DepthDetail.name(choice) + " saved, running short side "
                + detailRunning + " at " + next + (warning != null ? ", " + warning : ""));
    }

    // The Diorama tab's values handed down as they stand, the diorama's and
    // the depth filters' together
    private void applyDiorama() {
        if (prefConfig == null || nativeCtx == 0) {
            return;
        }
        // What the session runs for the hole fill wins over what was stored
        prefConfig.vrTune[TUNE_HOLES] = Tune.clamp(TUNE_HOLES, holeFill);
        prefConfig.vrTune[TUNE_MERGE] = holeMerge ? 1 : 0;
        prefConfig.vrTune[TUNE_DILATION] = Tune.clamp(TUNE_DILATION, edgeDilation);
        nativeSetTune(nativeCtx, prefConfig.vrTune);
    }

    // A Diorama tab value moved on the panel (already in force natively), or
    // flipped by its A/B button: kept here and stored under its key, and the
    // ones other parts of this side follow (the hole fill's network, the
    // view) told
    private void setTuneValue(int packed, boolean ab) {
        int id = packed / TUNE_PACK;
        if (id < 0 || id >= TUNE_COUNT || prefConfig == null) {
            return;
        }
        int units = Tune.clamp(id, packed % TUNE_PACK - TUNE_PACK / 2);
        prefConfig.vrTune[id] = units;
        storeTune(id, units);
        Diorama.Settings d = prefConfig.vrDiorama;
        switch (id) {
            case TUNE_VIEW: d.setView(units); break;
            case TUNE_GRID: d.grid = units; break;
            case TUNE_RELIEF: d.relief = units / 100.0f; break;
            case TUNE_CUT: d.cut = units / 1000.0f; break;
            case TUNE_CURVE: d.curve = units / 100.0f; break;
            case TUNE_BACKDROP: d.back = units; break;
            case TUNE_BOX: d.box = units > 0; break;
            case TUNE_MERGE:
                holeMerge = units != 0;
                prefConfig.vrHoleMerge = holeMerge;
                break;
            case TUNE_DILATION:
                edgeDilation = units;
                prefConfig.vrEdgeDilation = units;
                break;
            case TUNE_HOLES:
                holeFill = units;
                prefConfig.vrHoleFill = units;
                if (units == HOLE_FILL_NET && prefConfig.vrDepthMode == DEPTH_MODE_MODEL) {
                    startNetThread();
                }
                break;
            default:
                break;
        }
        String said = ab ? Tune.abNotice(id, units)
                : Tune.LABELS[id] + " " + Tune.format(id, units);
        if (ab) {
            showNotice(said, null);
        }
        FileLog.event("diorama tab: " + said + " saved");
    }

    private void storeTune(int id, int units) {
        SharedPreferences.Editor e = PreferenceManager.getDefaultSharedPreferences(prefsContext)
                .edit();
        for (Tune.Stored st : Tune.store(id, units)) {
            if (st.value instanceof Integer) {
                e.putInt(st.key, (Integer)st.value);
            }
            else if (st.value instanceof Boolean) {
                e.putBoolean(st.key, (Boolean)st.value);
            }
            else {
                e.putString(st.key, String.valueOf(st.value));
            }
        }
        e.apply();
    }

    /**
     * A cell of the 3D tab's view row: Screen or Diorama, already in force
     * natively, or the next step of the diorama's grid, relief, cut or curve.
     * Stored for the next session as the 2d settings' values. Frame loop.
     */
    private void setDioramaCell(int cell) {
        if (prefConfig == null) {
            return;
        }
        Diorama.Settings d = prefConfig.vrDiorama;
        if (!Diorama.applyCell(d, cell)) {
            return;
        }
        // A step of a value shows it, so it brings the diorama up too
        if (cell != DIORAMA_CELL_SCREEN && cell != DIORAMA_CELL_REAL) {
            d.setView(VIEW_DIORAMA);
        }
        int[] t = prefConfig.vrTune;
        t[TUNE_VIEW] = d.view();
        t[TUNE_GRID] = Tune.clamp(TUNE_GRID, d.grid);
        t[TUNE_RELIEF] = Tune.clamp(TUNE_RELIEF, Math.round(d.relief * 100.0f));
        t[TUNE_CUT] = Tune.clamp(TUNE_CUT, Math.round(d.cut * 1000.0f));
        t[TUNE_CURVE] = Tune.clamp(TUNE_CURVE, Math.round(d.curve * 100.0f));
        applyDiorama();
        PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                .putString(PreferenceConfiguration.VR_VIEW_MODE_PREF_STRING, Diorama.modeValue(d.view()))
                .putString(PreferenceConfiguration.VR_DIORAMA_GRID_PREF_STRING,
                        Integer.toString(d.grid))
                .putString(PreferenceConfiguration.VR_DIORAMA_RELIEF_PREF_STRING,
                        Diorama.percent(d.relief))
                .putString(PreferenceConfiguration.VR_DIORAMA_CUT_PREF_STRING,
                        Diorama.percent(d.cut))
                .putString(PreferenceConfiguration.VR_DIORAMA_CURVE_PREF_STRING,
                        Diorama.percent(d.curve))
                .apply();
        String said = Diorama.notice(d, cell);
        showNotice(said, null);
        FileLog.event("view: " + said + " saved");
    }

    // What the rate is capped at now: Auto's choice or the fixed setting
    private float rateCap() {
        if (rateAuto && rateGovernor != null) {
            return rateGovernor.rate();
        }
        return prefConfig != null ? prefConfig.vrDepthRate : DEPTH_RATE_DEFAULT;
    }

    /**
     * A cell of the 3D tab's rate row: Auto, or a fixed rate set live and
     * stored for the next session too. Frame loop only.
     */
    private void setRateChoice(int cell) {
        if (cell < 0 || cell >= DEPTH_RATE_CELLS) {
            return;
        }
        SharedPreferences.Editor editor =
                PreferenceManager.getDefaultSharedPreferences(prefsContext).edit();
        int ring = cell;
        if (cell == DEPTH_RATE_CELL_AUTO) {
            rateAuto = true;
            rateGovernor = new DepthRateGovernor(rateCap());
            rateWindowNs = 0;
            editor.putBoolean(PreferenceConfiguration.VR_DEPTH_RATE_AUTO_PREF_STRING, true);
            nativeSetDepthRateLive(nativeCtx, rateGovernor.rate(), true);
            showNotice("Depth rate auto, from " + rateGovernor.rate() + "/s", null);
            FileLog.event("depth rate Auto saved, starting at " + rateGovernor.rate());
        }
        else {
            // A step goes from what runs now, Auto's choice included
            float from = rateAuto && rateGovernor != null ? rateGovernor.rate()
                    : (prefConfig != null ? prefConfig.vrDepthRate : DEPTH_RATE_DEFAULT);
            float rate = XrPanels.applyRateCell(cell, from);
            rateAuto = false;
            if (prefConfig != null) {
                prefConfig.vrDepthRate = rate;
                prefConfig.vrDepthRateAuto = false;
            }
            editor.putBoolean(PreferenceConfiguration.VR_DEPTH_RATE_AUTO_PREF_STRING, false)
                    .putString(PreferenceConfiguration.VR_DEPTH_RATE_TEXT_PREF_STRING,
                            DepthRates.format(rate));
            nativeSetDepthRateLive(nativeCtx, rate, false);
            ring = XrPanels.cellForRate(rate);
            float hz = nativeGetDisplayRate(nativeCtx);
            showNotice("Depth rate " + DepthRates.format(rate) + "/s",
                    hz > 0.0f && rate > hz ? "one map a frame at most, " + Math.round(hz)
                            + " Hz display" : null);
            FileLog.event("depth rate " + DepthRates.format(rate) + " maps/s saved");
        }
        editor.apply();
        nativeSetRateCell(nativeCtx, ring);
    }

    /**
     * Auto's rate governor, a window every DETAIL_WINDOW_NS. Frame loop, with
     * the model running and the 3D on.
     */
    private void stepRate() {
        if (!rateAuto || rateGovernor == null) {
            return;
        }
        long now = System.nanoTime();
        if (rateWindowNs == 0) {
            rateWindowNs = now;
            rateMapsSeen = mapsMade.get();
            rateInferenceSeen = mapsInferenceNs.get();
            return;
        }
        if (now - rateWindowNs < DETAIL_WINDOW_NS) {
            return;
        }
        long made = mapsMade.get();
        long spent = mapsInferenceNs.get();
        int maps = (int)(made - rateMapsSeen);
        float inferenceMs = maps > 0 ? (spent - rateInferenceSeen) / 1e6f / maps : 0.0f;
        rateWindowNs = now;
        rateMapsSeen = made;
        rateInferenceSeen = spent;

        // With the detail on Auto it moves first, down to its floor and up to
        // its top, before the rate does
        boolean detailAuto = detailSteps && detailChoice == DepthDetail.AUTO
                && detailGovernor != null;
        boolean canDrop = detailAuto && detailGovernor.canStepDown();
        boolean canRise = detailAuto && detailGovernor.climbing();
        float target = nativeGetDepthTarget(nativeCtx);
        int before = rateGovernor.rate();
        int move = rateGovernor.window(now / 1000000L, maps, inferenceMs, target, canDrop,
                canRise);
        if (move == DepthRateGovernor.HOLD) {
            return;
        }
        nativeSetDepthRateLive(nativeCtx, rateGovernor.rate(), true);
        FileLog.event(String.format(Locale.US,
                "depth rate auto %s from %d to %d: %d maps, inference %.1f ms, running at %s",
                move == DepthRateGovernor.UP ? "up" : "down", before, rateGovernor.rate(), maps,
                inferenceMs, DepthRates.format(target)));
    }

    /**
     * Starts the inpaint network's thread, once a session, the first time the
     * network is the hole fill with the depth model running. It binds a
     * context of its own in the share group, idles while another fill is
     * chosen or the 3D is off, and ends with the session. Frame loop or the
     * session's start.
     */
    private void startNetThread() {
        if (netThread != null || nativeCtx == 0 || prefsContext == null) {
            return;
        }
        final Context app = prefsContext;
        netExit = false;
        netThread = new Thread() {
            @Override
            public void run() {
                if (!nativeBindNetContext(nativeCtx)) {
                    LimeLog.severe("Inpaint net context would not bind, the fill stands in for it");
                    netRuntime = "no context, fill instead";
                    return;
                }
                // Each padded size is built on its own thread in the
                // background, its breadcrumbs written right before
                InpaintNetSource source = new InpaintNetSource(app,
                        prefConfig != null ? prefConfig.vrModelCache
                                : ShapedModelPool.CAPACITY_DEFAULT,
                        new ShapedModelPool.Listener() {
                            @Override
                            public void beforeBuild(DepthSize padded) {
                                sayBeforeFirstNet(padded, netShort);
                            }
                        });
                netSource = source;
                try {
                    runNet(source);
                } finally {
                    nativeNetFillCancel(nativeCtx);
                    netSource = null;
                    source.release();
                    // A session that ends on its own is no crash
                    clearNetTrial();
                    nativeUnbindNetContext(nativeCtx);
                }
            }
        };
        netThread.setName("Video - XR Inpaint net");
        netThread.start();
        FileLog.event("inpaint net thread started, short " + netShort + " at "
                + InpaintNet.rateName(netRate));
    }

    /** Ends the network's thread and waits it out, a run included. Frame loop's thread. */
    private void stopNetThread() {
        Thread thread = netThread;
        if (thread == null) {
            return;
        }
        netExit = true;
        boolean interrupted = false;
        while (thread.isAlive()) {
            try {
                thread.join();
            } catch (InterruptedException e) {
                interrupted = true;
            }
        }
        if (interrupted) {
            Thread.currentThread().interrupt();
        }
        netThread = null;
    }

    private static void sleepMs(long ms) {
        try {
            Thread.sleep(Math.max(1, ms));
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    /**
     * The network's loop: an eye at a time when the schedule says, asked of
     * the frame loop, which draws it on its next frame; a capture older than
     * InpaintNet.JOB_STALE_NS by the time it is taken (a size being built,
     * say) is dropped and asked for again. A new size is said in the log and
     * the native last words before it is built and run.
     */
    private void runNet(InpaintNetSource source) {
        InpaintNet.Schedule schedule = new InpaintNet.Schedule(netRate);
        long windowStart = System.nanoTime();
        int windowPairs = 0;
        long windowRunNs = 0;
        int windowRuns = 0;
        while (!netExit) {
            if (holeFill != HOLE_FILL_NET || !stereoLive) {
                nativeNetFillCancel(nativeCtx);
                schedule.reset();
                netBuilding = null;
                if (source.active()) {
                    source.release();
                    netSize = null;
                    netRuntime = null;
                    clearNetTrial();
                    FileLog.event("inpaint net idle, its interpreter released");
                }
                sleepMs(100);
                continue;
            }
            schedule.setRate(netRate);
            long now = System.nanoTime();
            long maps = mapsMade.get();
            if (!schedule.due(now, maps)) {
                sleepMs(Math.min(20, schedule.waitNs(now, maps) / 1000000L));
                continue;
            }
            // A size building in the background: no capture asked for until
            // it is there, the fill stands in meanwhile
            DepthSize building = netBuilding;
            if (building != null) {
                int st = source.state(building);
                if (st == ShapedModelPool.BUILDING || st == ShapedModelPool.QUEUED) {
                    sleepMs(50);
                    continue;
                }
                netBuilding = null;
            }
            int side = netShort;
            int eye = schedule.start(now, maps);
            if (!nativeNetFillRequest(nativeCtx, eye, side)) {
                nativeNetFillCancel(nativeCtx);
                schedule.finished(false);
                continue;
            }
            int got = 0;
            while (got == 0 && !netExit && holeFill == HOLE_FILL_NET && stereoLive) {
                got = nativeNetFillWait(nativeCtx, 100);
            }
            if (got <= 0) {
                nativeNetFillCancel(nativeCtx);
                schedule.finished(false);
                continue;
            }
            int capEye = (got >>> 30) & 1;
            int w = (got >> 15) & 0x7FFF;
            int h = got & 0x7FFF;
            DepthSize padded = InpaintNet.paddedSize(w, h);
            int st = source.request(padded);
            if (st != ShapedModelPool.READY) {
                // Frees the capture for the next ask
                nativeNetFillTake(nativeCtx, null, 0);
                schedule.finished(false);
                if (st == ShapedModelPool.FAILED) {
                    netSize = null;
                    netRuntime = "would not load at " + padded + ", fill instead";
                    sleepMs(1000);
                }
                else {
                    netBuilding = padded;
                    netRuntime = "building " + padded + " in the background, fill meanwhile";
                }
                continue;
            }
            source.stage(padded);
            netSize = padded;
            int taken = nativeNetFillTake(nativeCtx, source.input(), 0);
            long age = nativeNetFillCaptureAgeNs(nativeCtx);
            if (taken <= 0 || InpaintNet.staleJob(age)) {
                schedule.finished(false);
                continue;
            }
            boolean ok = source.run(padded);
            netRuntime = source.runtimeLabel();
            if (ok) {
                ok = nativeNetFillPut(nativeCtx, source.output(), capEye, w, h);
            }
            schedule.finished(ok);
            if (!ok) {
                sleepMs(200);
                continue;
            }
            netTrialRun(Math.min(w, h));
            windowRunNs += (long)(source.lastRunMs() * 1e6f);
            windowRuns++;
            if (capEye == 1) {
                windowPairs++;
            }
            long t = System.nanoTime();
            if (t - windowStart >= 2000000000L) {
                netRunMs = windowRunNs / 1e6f / windowRuns;
                netPairsPerSecond = windowPairs * 1e9f / (t - windowStart);
                LimeLog.info(String.format(java.util.Locale.US,
                        "Inpaint net (%s): %s, %.1f ms a run, %.1f pairs/s of %s, capture age %.0f ms",
                        source.runtimeLabel(), padded, netRunMs, netPairsPerSecond,
                        InpaintNet.rateName(netRate), age / 1e6));
                windowStart = t;
                windowPairs = 0;
                windowRuns = 0;
                windowRunNs = 0;
            }
            else if (netRunMs == 0.0f) {
                netRunMs = source.lastRunMs();
            }
            float depthHz = lastMapsPerSecond;
            nativeNetFillSet(nativeCtx, netShort, netRate, InpaintNet.fillStaleNs(netRate,
                    (long)(netRunMs * 1e6f), depthHz > 0.0f ? (long)(1e9f / depthHz) : 0));
        }
    }

    /**
     * A cell of the 3D tab's network row: its short side a step down or up,
     * its rate with the depth, or a step down or up, live and stored for the
     * next session as the 2d settings' numbers. Frame loop.
     */
    private void setNetCell(int cell) {
        float[] next = InpaintNet.applyCell(cell, netShort, netRate);
        netShort = (int)next[0];
        netRate = next[1];
        if (prefConfig != null) {
            prefConfig.vrInpaintNetShort = netShort;
            prefConfig.vrInpaintNetRate = netRate;
        }
        PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                .putString(PreferenceConfiguration.VR_INPAINT_NET_SHORT_PREF_STRING,
                        Integer.toString(netShort))
                .putString(PreferenceConfiguration.VR_INPAINT_NET_RATE_PREF_STRING,
                        DepthRates.format(netRate))
                .apply();
        String warning = InpaintNetGuard.warning(netShort, netBroken, netStable);
        netWarning = warning;
        nativeNetFillSet(nativeCtx, netShort, netRate, InpaintNet.fillStaleNs(netRate,
                (long)(netRunMs * 1e6f), 0));
        showNotice("Inpaint net " + netShort + " short at " + InpaintNet.rateName(netRate),
                warning != null ? warning + ", running it anyway" : null);
        FileLog.event("inpaint net short " + netShort + " at " + InpaintNet.rateName(netRate)
                + " saved" + (warning != null ? ", " + warning : ""));
    }

    /** The network's guard at the start of a session, as readDetailGuard. */
    private void readNetGuard(Context context) {
        SharedPreferences sp = PreferenceManager.getDefaultSharedPreferences(context);
        int trial = sp.getInt(InpaintNetGuard.TRIAL_PREF, -1);
        java.util.Set<Integer> broken = DepthDetailGuard.afterStart(
                DepthDetailGuard.parse(sp.getString(InpaintNetGuard.BROKEN_PREF, null)), trial);
        netBroken.clear();
        netBroken.addAll(broken);
        netStable = sp.getInt(InpaintNetGuard.STABLE_PREF, 0);
        if (DepthDetailGuard.isSide(trial)) {
            sp.edit().remove(InpaintNetGuard.TRIAL_PREF)
                    .putString(InpaintNetGuard.BROKEN_PREF, DepthDetailGuard.format(broken))
                    .commit();
            LimeLog.warning("Inpaint net short side " + trial + " was still on trial when the app"
                    + " last ended, picking it warns");
        }
        if (!broken.isEmpty()) {
            FileLog.event("inpaint net guard: short sides that ended the app "
                    + DepthDetailGuard.format(broken) + ", largest that ran " + netStable);
        }
    }

    /**
     * Before the network's first run at a size: its short side on trial,
     * written at once, and the size to the log synchronously and to the
     * native last words, so a crash inside the GPU delegate leaves them
     * behind. The network's thread.
     */
    private void sayBeforeFirstNet(DepthSize padded, int side) {
        String words = String.format(java.util.Locale.US,
                "inpaint net building %s (short %d, rate %s), gpu first",
                padded, side, InpaintNet.rateName(netRate));
        Context context = prefsContext;
        if (DepthDetailGuard.isSide(side) && !netProven.contains(side) && side != netTrialSide
                && context != null) {
            netTrialSide = side;
            netTrialRuns = 0;
            PreferenceManager.getDefaultSharedPreferences(context).edit()
                    .putInt(InpaintNetGuard.TRIAL_PREF, side)
                    .putString(ExitReasons.LAST_WORDS_PREF, words).commit();
        }
        FileLog.eventSync(words);
        nativeSetLastWords(words);
    }

    // A run at a side; enough of them and it is off trial. The network's thread.
    private void netTrialRun(int side) {
        if (side != netTrialSide || ++netTrialRuns < InpaintNetGuard.PROVEN_RUNS) {
            return;
        }
        netProven.add(side);
        Context context = prefsContext;
        int stable = DepthDetailGuard.proven(netStable, side);
        if (stable != netStable && context != null) {
            netStable = stable;
            PreferenceManager.getDefaultSharedPreferences(context).edit()
                    .putInt(InpaintNetGuard.STABLE_PREF, stable).apply();
        }
        if (netBroken.remove(side) && context != null) {
            PreferenceManager.getDefaultSharedPreferences(context).edit()
                    .putString(InpaintNetGuard.BROKEN_PREF, DepthDetailGuard.format(netBroken))
                    .apply();
            FileLog.event("inpaint net short side " + side + " ran "
                    + InpaintNetGuard.PROVEN_RUNS + " times, off the broken list");
        }
        netWarning = InpaintNetGuard.warning(netShort, netBroken, netStable);
        nativeSetLastWords(null);
        clearNetTrial();
    }

    private void clearNetTrial() {
        Context context = prefsContext;
        if (netTrialSide < 0 || context == null) {
            return;
        }
        netTrialSide = -1;
        PreferenceManager.getDefaultSharedPreferences(context).edit()
                .remove(InpaintNetGuard.TRIAL_PREF).commit();
    }

    /**
     * Reads the detail guard at the start of a session: a short side still
     * on trial is one the app died running last time, and goes on the broken
     * list, which Auto keeps under and a choice by hand is warned about.
     */
    private void readDetailGuard(Context context) {
        SharedPreferences sp = PreferenceManager.getDefaultSharedPreferences(context);
        int trial = sp.getInt(DepthDetailGuard.TRIAL_PREF, -1);
        java.util.Set<Integer> broken = DepthDetailGuard.afterStart(
                DepthDetailGuard.parse(sp.getString(DepthDetailGuard.BROKEN_PREF, null)), trial);
        detailBroken.clear();
        detailBroken.addAll(broken);
        stableSide = sp.getInt(DepthDetailGuard.STABLE_PREF, 0);
        if (DepthDetailGuard.isSide(trial)) {
            sp.edit().remove(DepthDetailGuard.TRIAL_PREF)
                    .putString(DepthDetailGuard.BROKEN_PREF, DepthDetailGuard.format(broken))
                    .commit();
            LimeLog.warning("Depth short side " + trial + " was still on trial when the app last"
                    + " ended, so Auto keeps under it and picking it by hand warns");
        }
        if (!broken.isEmpty()) {
            FileLog.event("depth guard: short sides that ended the app "
                    + DepthDetailGuard.format(broken) + ", largest that ran " + stableSide);
        }
    }

    /**
     * Before a size's first maps: its short side goes on trial, written at
     * once, and the size and what led to it go to the log, synchronously, and
     * to the native last words, so a crash inside the GPU delegate on it
     * leaves both behind (moonlight.log, and the exit reason the next start
     * reads). Depth thread.
     */
    private void sayBeforeFirstMaps(DepthSize size, String why) {
        int side = DepthInput.shortSide(size);
        String words = String.format(Locale.US,
                "depth model first maps at %s (short %d, choice %s, %s), %s",
                size, side, DepthDetail.name(detailChoice), modelRuntimeOr("gpu"), why);
        markDetailTrial(side, words);
        FileLog.eventSync(words);
        nativeSetLastWords(words);
    }

    private String modelRuntimeOr(String fallback) {
        String runtime = modelRuntime;
        return runtime != null ? runtime : fallback;
    }

    // Before a side's first maps, written at once, since what it guards
    // against ends the process. Depth thread.
    private void markDetailTrial(int side, String words) {
        synchronized (guardLock) {
            markDetailTrialLocked(side, words);
        }
    }

    // Size builds call this from their own threads now, the depth thread
    // the map count, so the two share a lock
    private final Object guardLock = new Object();

    private void markDetailTrialLocked(int side, String words) {
        Context context = guardContext;
        if (!DepthDetailGuard.isSide(side) || detailProven.contains(side) || side == trialSide
                || context == null) {
            return;
        }
        trialSide = side;
        trialMaps = 0;
        PreferenceManager.getDefaultSharedPreferences(context).edit()
                .putInt(DepthDetailGuard.TRIAL_PREF, side)
                .putString(ExitReasons.LAST_WORDS_PREF, words).commit();
    }

    // A map made at a side; enough of them and it is off trial and counts as
    // one that runs here. Depth thread.
    private void detailTrialMap(int side) {
        synchronized (guardLock) {
            detailTrialMapLocked(side);
        }
    }

    private void detailTrialMapLocked(int side) {
        if (side != trialSide || ++trialMaps < DepthDetailGuard.PROVEN_MAPS) {
            return;
        }
        detailProven.add(side);
        int stable = DepthDetailGuard.proven(stableSide, side);
        Context context = guardContext;
        if (stable != stableSide && context != null) {
            stableSide = stable;
            PreferenceManager.getDefaultSharedPreferences(context).edit()
                    .putInt(DepthDetailGuard.STABLE_PREF, stable).apply();
        }
        if (detailBroken.remove(side)) {
            writeDetailBroken();
            FileLog.event("depth short side " + side + " ran " + DepthDetailGuard.PROVEN_MAPS
                    + " maps, off the broken list");
        }
        if (sideWarning != null
                && DepthDetailGuard.warning(side, detailBroken, stableSide) == null) {
            sideWarning = null;
        }
        nativeSetLastWords(null);
        clearDetailTrial();
    }

    private void clearDetailTrial() {
        Context context = guardContext;
        if (trialSide < 0 || context == null) {
            return;
        }
        trialSide = -1;
        PreferenceManager.getDefaultSharedPreferences(context).edit()
                .remove(DepthDetailGuard.TRIAL_PREF)
                .remove(ExitReasons.LAST_WORDS_PREF).commit();
    }

    private void writeDetailBroken() {
        if (prefsContext == null) {
            return;
        }
        PreferenceManager.getDefaultSharedPreferences(prefsContext).edit()
                .putString(DepthDetailGuard.BROKEN_PREF, DepthDetailGuard.format(detailBroken))
                .apply();
    }

    /**
     * Auto's governor, a window every DETAIL_WINDOW_NS, and a step the model
     * would not load taken out of its range whatever the choice. Frame loop,
     * with the model running and the 3D on.
     */
    private void stepDetail() {
        if (!detailSteps) {
            return;
        }
        long now = System.nanoTime();
        int dropped = detailDropped;
        if (dropped >= 0) {
            detailDropped = -1;
            int step = DepthDetail.stepFor(dropped);
            if (step >= 0) {
                detailGovernor.dropStep(step, now / 1000000L);
            }
            if (detailRunning == dropped) {
                // Not even the CPU would build it, so the session goes back to
                // Auto's step rather than making no maps at all
                detailRunning = DepthDetail.side(detailGovernor.detail());
            }
            LimeLog.warning("Depth short side " + dropped
                    + " would not load, running short side " + detailRunning);
            showNotice("Depth input short " + dropped + " would not load",
                    "running " + detailRunning + " instead");
        }
        if (!DepthDetail.isAuto(detailChoice)) {
            return;
        }
        if (detailWindowNs == 0) {
            detailWindowNs = now;
            detailMapsSeen = mapsMade.get();
            detailInferenceSeen = mapsInferenceNs.get();
            return;
        }
        if (now - detailWindowNs < DETAIL_WINDOW_NS) {
            return;
        }
        long made = mapsMade.get();
        long spent = mapsInferenceNs.get();
        int maps = (int)(made - detailMapsSeen);
        float inferenceMs = maps > 0 ? (spent - detailInferenceSeen) / 1e6f / maps : 0.0f;
        detailWindowNs = now;
        detailMapsSeen = made;
        detailInferenceSeen = spent;

        // Judged against what the model can be asked for: one map a new
        // frame at most, so a rate past the display's is the display's
        float cap = DepthRates.reachable(rateCap(), nativeGetDisplayRate(nativeCtx));
        float target = DepthRates.reachable(nativeGetDepthTarget(nativeCtx), cap);
        int before = detailGovernor.detail();
        int move = detailGovernor.window(now / 1000000L, maps, inferenceMs, cap, target);
        if (move == DepthDetailGovernor.HOLD) {
            return;
        }
        detailRunning = DepthDetail.side(detailGovernor.detail());
        boolean forRate = move == DepthDetailGovernor.DOWN && detailGovernor.lastDownForRate();
        if (forRate) {
            nativeRestoreDepthRate(nativeCtx);
        }
        FileLog.event(String.format(Locale.US,
                "depth detail %s from %s to %s: %d maps, inference %.1f ms, rate %s of %s%s",
                move == DepthDetailGovernor.UP ? "up" : "down", DepthDetail.side(before),
                detailRunning, maps, inferenceMs, DepthRates.format(target),
                DepthRates.format(cap),
                forRate ? ", rate given back" : ""));
    }

    /**
     * Asks the GPU for a downscaled copy of the frame just latched, into a
     * free pair, and wakes the stage thread. Only this stays on the frame
     * loop, since it has to sample the video texture this context owns, and
     * it only queues work: the stage thread waits for the pixels itself, in
     * nativeFinishDepthCapture.
     */
    /**
     * The size to capture at: the crop's own shape at the short side
     * running, held back until it has stayed a while and snapped so jitter
     * makes no new shape, and only once the model has that size built. Until
     * then the new crop is captured into the size running, stretched, and
     * the model keeps making maps while the new size builds in the
     * background. Frame loop.
     */
    private DepthSize captureShape() {
        MidasDepthSource model = depthModel;
        if (captureSize == null) {
            captureSize = model != null ? model.size()
                    : DepthInput.next(null, detailRunning, shownAspect());
        }
        DepthSize want = shapeHold.next(captureSize,
                DepthInput.next(captureSize, detailRunning, shownAspect()),
                System.nanoTime() / 1000000L);
        if (model == null || want.equals(captureSize)) {
            return captureSize;
        }
        int state = model.requestShape(want);
        if (state == ShapedModelPool.READY) {
            captureSize = want;
            shapeFailedSaid = null;
        }
        else if (state == ShapedModelPool.FAILED && !want.equals(shapeFailedSaid)) {
            shapeFailedSaid = want;
            FileLog.event("depth model would not build " + want + ", staying at " + captureSize);
            // Another short side that will not load is out of Auto's reach;
            // another shape at the same side only keeps the stretch
            if (DepthInput.shortSide(want) != DepthInput.shortSide(captureSize)) {
                detailDropped = DepthInput.shortSide(want);
            }
        }
        return captureSize;
    }

    private void startDepthCapture() {
        int pair;
        synchronized (depthLock) {
            pair = pairs.forCapture();
            if (pair < 0) {
                skippedFrames++;
                return;
            }
        }

        // Still free as far as the lock knows, but only this thread hands out
        // free pairs, so it is this capture's until it is marked below
        // In the picture's own shape at the short side running
        DepthSize size = null;
        if (detailSteps) {
            size = captureShape();
        }
        pairSize[pair] = size;
        pairCaptureNs[pair] = nativeCaptureDepthInput(nativeCtx, texMatrix, pair,
                size != null ? size.width : 0, size != null ? size.height : 0);
        pairFrameIndex[pair] = videoFrameIndex;
        pairFrameNs[pair] = System.nanoTime();

        synchronized (depthLock) {
            pairs.captured(pair);
            depthLock.notifyAll();
        }
    }

    /**
     * Draws the stats into the overlay layer. Called about once a second from
     * whichever thread produced them, never from the frame loop, so the
     * bitmap work cannot stall frame submission.
     *
     * The renderer appends its own numbers, since decode and network stats
     * come from the decoder but warp, inference and depth age only exist here.
     */
    public void setOverlayText(String text) {
        if (nativeCtx == 0) {
            return;
        }
        // The previous one has not been picked up yet, so skip this update
        // rather than write a buffer the frame loop may be reading
        if (pendingOverlay.get() != null) {
            return;
        }

        if (overlayBitmap == null) {
            overlayBitmap = Bitmap.createBitmap(OVERLAY_WIDTH, OVERLAY_HEIGHT,
                    Bitmap.Config.ARGB_8888);
            overlayCanvas = new Canvas(overlayBitmap);
            overlayPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
            overlayPaint.setTypeface(Typeface.MONOSPACE);
            overlayPaint.setTextSize(OverlayLayout.TEXT_SIZE);
            overlayPaint.setColor(Color.WHITE);
            overlayAdvance = overlayPaint.measureText("M") / OverlayLayout.TEXT_SIZE;
            overlayBuffers = new ByteBuffer[2];
            for (int i = 0; i < overlayBuffers.length; i++) {
                overlayBuffers[i] = ByteBuffer.allocateDirect(OVERLAY_WIDTH * OVERLAY_HEIGHT * 4);
                overlayBuffers[i].order(ByteOrder.nativeOrder());
            }
        }

        // The time and the battery first, so a long session has both in view
        XrClock now = clock;
        String first = now != null ? now.line(System.currentTimeMillis()) + '\n' : "";
        // Every line shown: long ones wrapped, the size stepped down if the
        // lines outgrow the texture, the panel as big as they are
        OverlayLayout.Result layout = OverlayLayout.layout(first + text + '\n' + rendererStats(),
                overlayAdvance, OVERLAY_WIDTH, OVERLAY_HEIGHT);
        overlayPaint.setTextSize(layout.textSize);
        overlayCanvas.drawColor(0, PorterDuff.Mode.CLEAR);
        // Centred on the texture's height, so the native side's sub image is
        // the same rect whichever way up the runtime reads the texture
        float top = (OVERLAY_HEIGHT - layout.height) / 2;
        // Texture rows run bottom up, so draw mirrored and let the upload put
        // it back the right way round
        overlayCanvas.save();
        overlayCanvas.translate(0.0f, OVERLAY_HEIGHT);
        overlayCanvas.scale(1.0f, -1.0f);
        // Dark backing so the text stays readable over any content
        overlayPaint.setColor(0xB0000000);
        overlayCanvas.drawRect(0.0f, top, layout.width, top + layout.height, overlayPaint);
        overlayPaint.setColor(Color.WHITE);
        for (int i = 0; i < layout.lines.size(); i++) {
            overlayCanvas.drawText(layout.lines.get(i), OverlayLayout.PAD, top + layout.baseline(i),
                    overlayPaint);
        }
        overlayCanvas.restore();
        overlayUsedW = layout.width;
        overlayUsedH = layout.height;

        ByteBuffer buf = overlayBuffers[overlayBufferIndex];
        overlayBufferIndex = (overlayBufferIndex + 1) % overlayBuffers.length;
        buf.rewind();
        overlayBitmap.copyPixelsToBuffer(buf);
        buf.rewind();
        pendingOverlay.set(buf);
    }

    private String rendererStats() {
        float warpMs, displayHz, askedHz, dilateMs;
        float depthTarget;
        int inpaintSize, netShown;
        synchronized (nativeLock) {
            if (nativeCtx == 0) {
                return "";
            }
            warpMs = nativeGetWarpGpuMs(nativeCtx);
            displayHz = nativeGetDisplayRate(nativeCtx);
            askedHz = nativeGetAskedRate(nativeCtx);
            depthTarget = nativeGetDepthTarget(nativeCtx);
            dilateMs = nativeGetDilateMs(nativeCtx);
            inpaintSize = nativeGetInpaintSize(nativeCtx);
            netShown = nativeNetFillShown(nativeCtx);
        }
        StringBuilder sb = new StringBuilder();
        if (displayHz > 0.0f) {
            sb.append("Display: ").append(Math.round(displayHz)).append(" Hz");
            // Still on its way, or the runtime would not move
            if (askedHz > 0.0f && Math.abs(askedHz - displayHz) > 0.5f) {
                sb.append(", ").append(Math.round(askedHz)).append(" asked");
            }
            sb.append('\n');
        }
        sb.append(String.format("Warp GPU: %.2f ms", warpMs));
        // Round 9 test 2: the layers a frame with the settings panel carries
        String layerLine = nativeCtx != 0 ? nativeGetLayerLine(nativeCtx) : null;
        if (layerLine != null) {
            sb.append('\n').append(layerLine);
        }
        // Round 9: the clocks the app is given, and once a minute in the log
        String clocks = ClockReader.line(EyeRes.isQuest3(android.os.Build.MODEL));
        sb.append('\n').append(clocks);
        long nowMs = System.currentTimeMillis();
        if (nowMs - clocksLoggedMs > 60000) {
            clocksLoggedMs = nowMs;
            FileLog.event(clocks);
        }
        // Switched off from the bar or the 3D tab, the model's numbers are
        // the last ones it had and mean nothing, so they make way for saying so
        boolean switchedOff = !stereoLive && prefConfig != null
                && prefConfig.vrDepthMode != DEPTH_MODE_OFF;
        if (depthReady) {
            sb.append('\n').append("Depth model: ").append(depthLabel);
            DepthSize running = modelSize;
            if (detailSteps && running != null) {
                sb.append('\n').append(DepthDetail.overlayLine(detailChoice, running,
                        modelRuntime));
                long switchMs = modelSwitchMs;
                if (switchMs >= 0) {
                    sb.append(String.format(Locale.US, ", moved in %d ms", switchMs));
                }
                MidasDepthSource model = depthModel;
                String cache = model != null ? model.cacheLine() : null;
                if (cache != null) {
                    sb.append('\n').append(cache);
                }
                String warning = sideWarning;
                if (warning != null) {
                    sb.append('\n').append("Warning: ").append(warning);
                }
            }
            sb.append('\n').append(HoleFill.overlayLine(holeFill, holeMerge, edgeDilation,
                    dilateMs, inpaintSize, inpaintRate));
            if (holeFill == HOLE_FILL_NET) {
                sb.append('\n').append(InpaintNet.overlayLine(netSize, netRunMs,
                        netPairsPerSecond, netRate, netRuntime, netShown));
                InpaintNetSource net = netSource;
                String netCache = net != null ? net.cacheLine() : null;
                if (netCache != null) {
                    sb.append('\n').append(netCache);
                }
                String warning = netWarning;
                if (warning != null) {
                    sb.append('\n').append("Warning: ").append(warning);
                }
            }
        }
        float[] crop = cropNow;
        if (!XrCrop.isNone(crop)) {
            sb.append('\n').append("Crop: ").append(XrCrop.name(cropMode)).append(' ')
                    .append(XrCrop.describe(crop));
        }
        if (switchedOff) {
            sb.append('\n').append(depthReady ? "3D: off, depth model idle" : "3D: off");
        }
        else if (depthReady) {
            sb.append('\n').append(DepthRates.overlayLine(lastMapsPerSecond, depthTarget,
                    rateAuto, displayHz));
            String diorama = nativeGetDioramaLine(nativeCtx);
            if (diorama != null) {
                sb.append('\n').append(diorama);
            }
            sb.append('\n').append(String.format("Depth inference: %.1f ms", lastInferenceMs));
            sb.append('\n').append(String.format("Depth age: %.0f ms", lastDepthAgeMs));
            sb.append('\n').append("Depth frames skipped: ").append(lastDepthSkips);
        }
        return sb.toString();
    }

    private static String msPer(long totalNs, long count) {
        return String.format("%.2f", totalNs / (double)count / 1000000.0);
    }

    public Surface getInputSurface() {
        return inputSurface;
    }

    // May run on any thread, the frame loop picks the counter up on its own
    @Override
    public void onFrameAvailable(SurfaceTexture st) {
        pendingFrames.incrementAndGet();
        framesArrived.incrementAndGet();
    }

    /** Frames queued into the input surface since the start. Any thread. */
    public long getFramesArrived() {
        return framesArrived.get();
    }

    /**
     * Stops the frame loop and destroys the OpenXR session. The codec-facing
     * surface stays valid until cleanup(). The join is bounded by one
     * xrWaitFrame period plus teardown.
     */
    public void prepareForStop() {
        stopping = true;

        if (renderThread != null) {
            try {
                renderThread.join(2000);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
            if (renderThread.isAlive()) {
                LimeLog.warning("XR render thread did not stop in time");
            }
        }
    }

    /**
     * Releases the surface handed to MediaCodec. Only call after the codec
     * has been released. A frame loop that has not stopped yet is still
     * reading the SurfaceTexture, so in that case the release is left for it
     * to do on its way out.
     */
    public void cleanup() {
        boolean releaseNow;
        synchronized (teardownLock) {
            releaseNow = renderThread == null || renderThreadDone;
            if (!releaseNow) {
                releaseOnExit = true;
            }
        }
        if (releaseNow) {
            releaseSurfaces();
        }
    }

    // The last thing the frame loop thread does, whichever way it ended
    private void finishRenderThread() {
        boolean release;
        synchronized (teardownLock) {
            renderThreadDone = true;
            release = releaseOnExit;
        }
        if (release) {
            releaseSurfaces();
        }
    }

    private void releaseSurfaces() {
        if (inputSurface != null) {
            inputSurface.release();
            inputSurface = null;
        }
        if (surfaceTexture != null) {
            surfaceTexture.release();
            surfaceTexture = null;
        }
    }
}
