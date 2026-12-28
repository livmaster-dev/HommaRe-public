package dev.recompkit;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.ParcelFileDescriptor;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.view.HapticFeedbackConstants;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;

import org.libsdl.app.SDLActivity;

/**
 * Loads the host library, which links SDL statically, and gives the launcher
 * (host/launcher/launcher_platform_android.cpp) the system pickers, content
 * URIs as file descriptors, and the import service.
 */
public class RecompActivity extends SDLActivity {
    static final int PICK_TREE = 0x5201;
    static final int PICK_ZIP = 0x5202;
    static final int PICK_SAVES = 0x5203;
    static final int CREATE_EXPORT = 0x5204;
    static final int PICK_FILES = 0x5205;

    static RecompActivity sActivity;
    static String sViewUri;
    static boolean sDesktop;

    /** A picker answered: `uris` is empty when the player cancelled. */
    static native void nativePicked(int request, String[] uris, String[] names);

    /** GOG.com's sign-in page answered (GogSignInActivity): "" when closed without signing in. */
    static native void nativeGogCode(String code);

    /**
     * libmain.so, after the shared libSDL3.so when the APK carries one: a
     * multi-game build (RECOMP_GAME_MODULES) shares one SDL between the app
     * and the game modules it loads (host/sdl/main.cpp run_game_module).
     */
    @Override
    protected String[] getLibraries() {
        File sdl = new File(getApplicationInfo().nativeLibraryDir, "libSDL3.so");
        return sdl.isFile() ? new String[] {"SDL3", "main"} : new String[] {"main"};
    }

    @Override
    protected void onCreate(android.os.Bundle savedInstanceState) {
        sDesktop = desktopForm();
        exportNativeEnvironment();
        // The manifest allows any orientation (phones rotate live to
        // portrait for the touch controls; tablets stay landscape). SDL sets
        // its own per-device-class orientation hint once it has a display to
        // measure (platform_ui_create_window, host/sdl/platform_ui_desktop.cpp)
        // and that hint is what actually holds a tablet in landscape once
        // SDL's (resizable) window exists. Before that - between this
        // activity starting and SDL's first window - there is no hint yet,
        // so this is the fallback that keeps a tablet from ever showing a
        // frame in portrait. A desktop-class device (a Chromebook) gets a
        // window the player sizes, so nothing is locked there.
        // A near-square screen is the exception (nearSquareScreen).
        if (!sDesktop && getResources().getConfiguration().smallestScreenWidthDp >= 600)
            setRequestedOrientation(nearSquareScreen() ? ActivityInfo.SCREEN_ORIENTATION_FULL_USER
                                                       : ActivityInfo.SCREEN_ORIENTATION_USER_LANDSCAPE);
        Logs.recordCrashes(this);
        unpackControlLayouts();
        File resources = getExternalFilesDir(null);
        if (resources != null) {
            try {
                unpackCoreAssets("mods/core", new File(resources, "mods/core"));
            } catch (Exception e) {
                android.util.Log.e("recomp", "Cannot unpack core mod resources", e);
            }
            unpackResources(resources);
        }
        super.onCreate(savedInstanceState);
        sActivity = this;
        // Android 13+ answers Back through the dispatcher (an app targeting
        // 16 gets neither onBackPressed nor the key, and the system put the
        // whole game in the background); older ones still call onBackPressed.
        if (Build.VERSION.SDK_INT >= 33)
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::onBackKey);
        // SDL's hidden text field (SDLDummyEdit), focused while the game takes
        // typing, keeps an EditText's frame: drawn over the game as a thin
        // box across the screen. It goes in without one.
        if (mLayout != null)
            mLayout.setOnHierarchyChangeListener(new android.view.ViewGroup.OnHierarchyChangeListener() {
                @Override
                public void onChildViewAdded(View parent, View child) {
                    if (child instanceof android.widget.EditText)
                        child.setBackgroundColor(android.graphics.Color.TRANSPARENT);
                }

                @Override
                public void onChildViewRemoved(View parent, View child) {}
            });
        takeViewIntent(getIntent());
    }

    /**
     * Whether this is a desktop-class device: a Chromebook (ChromeOS runs
     * Android apps in its ARCVM, with the keyboard and touchpad and in
     * windows the player resizes), Android's own desktop (a "pc"), or a
     * device with a keyboard and a mouse attached at start. The host then
     * behaves as the desktop builds do: a window rather than the whole
     * screen, the desktop's defaults and interface mods, no on-screen
     * controls unless asked for (platform_ui_touch_device). RECOMP_DEVICE_FORM
     * in switches.txt (desktop or touch) overrides it on the native side.
     */
    private boolean desktopForm() {
        android.content.pm.PackageManager pm = getPackageManager();
        if (pm.hasSystemFeature("org.chromium.arc") || pm.hasSystemFeature("org.chromium.arc.device_management")
                || pm.hasSystemFeature(android.content.pm.PackageManager.FEATURE_PC))
            return true;
        boolean keyboard = getResources().getConfiguration().keyboard
                == android.content.res.Configuration.KEYBOARD_QWERTY;
        boolean mouse = false;
        android.hardware.input.InputManager input =
                (android.hardware.input.InputManager) getSystemService(Context.INPUT_SERVICE);
        if (input != null) {
            for (int id : input.getInputDeviceIds()) {
                android.view.InputDevice device = input.getInputDevice(id);
                if (device != null && !device.isVirtual()
                        && (device.supportsSource(android.view.InputDevice.SOURCE_MOUSE)
                            || device.supportsSource(android.view.InputDevice.SOURCE_TOUCHPAD)))
                    mouse = true;
            }
        }
        return keyboard && mouse;
    }

    /**
     * A phone-class device: one of its screens is narrower than 600dp (a
     * foldable's outer one too, or a hinge), where the host offers the phone
     * interface as an iPhone has it (platform_ui_phone_interface).
     */
    private boolean phoneDevice() {
        if (getPackageManager().hasSystemFeature("android.hardware.sensor.hinge_angle"))
            return true;
        android.hardware.display.DisplayManager dm =
                (android.hardware.display.DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
        if (dm != null)
            for (android.view.Display d : dm.getDisplays()) {
                android.util.DisplayMetrics m = new android.util.DisplayMetrics();
                d.getRealMetrics(m);
                if (m.density > 0 && Math.min(m.widthPixels, m.heightPixels) / m.density < 600)
                    return true;
            }
        return getResources().getConfiguration().smallestScreenWidthDp < 600;
    }

    /** Asked by the host (host/sdl/platform_ui_desktop.cpp) once, at start. */
    public static boolean isDesktopForm() {
        return sDesktop;
    }

    /**
     * What the native side reads from its environment before SDL_main: the
     * innoextract the launcher runs to install from GOG installers, unpacked
     * by the system with the APK's libraries (the one folder an app may run
     * a program from), and the device's form.
     */
    private void exportNativeEnvironment() {
        try {
            File inno = new File(getApplicationInfo().nativeLibraryDir, "libinnoextract.so");
            if (inno.isFile())
                android.system.Os.setenv("RECOMP_INNOEXTRACT", inno.getPath(), false);
            android.system.Os.setenv("RECOMP_ANDROID_DESKTOP", sDesktop ? "1" : "0", true);
            android.system.Os.setenv("RECOMP_ANDROID_PHONE", phoneDevice() ? "1" : "0", true);
            // The screens the game's native views do not draw yet: the game
            // keeps drawing those itself (native/native_screens.c).
            try {
                Object skip = Class.forName("dev.recompkit.screens.NativeScreens").getMethod("skipped").invoke(null);
                if (skip instanceof String && !((String) skip).isEmpty())
                    android.system.Os.setenv("RECOMP_NATIVE_SCREENS_SKIP", (String) skip, false);
            } catch (ClassNotFoundException e) {
                // No native screens in this app.
            }
        } catch (Exception e) {
            android.util.Log.e("recomp", "Cannot set the native environment", e);
        }
    }

    /**
     * The APK's assets/resources (the launcher's files, the interface mods'
     * recipes, the profile seed, the other games' resources) into the app's
     * external files folder, which is the host's resources folder on Android.
     * Only when the APK changed since the last copy (its install time is the
     * stamp): an unchanged app starts without the work. Each top-level folder
     * it ships is replaced whole, so a file a newer build dropped goes; what
     * the player keeps there (profile/, Games/, game/) is never touched.
     */
    /** The player's own folders in the external files folder, in lower case. */
    static final java.util.Set<String> PLAYER_FOLDERS = new HashSet<>(Arrays.asList(
            "games", "game", "profile", "profiles", "switches.txt"));

    private void unpackResources(File base) {
        File stamp = new File(base, ".resources-stamp");
        String want;
        try {
            want = Long.toString(getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime);
        } catch (Exception e) {
            want = "";
        }
        try {
            if (stamp.isFile() && want.equals(new String(java.nio.file.Files.readAllBytes(stamp.toPath()))))
                return;
            String[] top = getAssets().list("resources");
            if (top == null)
                return;
            for (String name : top) {
                // Shared storage ignores case: a resource folder spelled like
                // one of the player's would replace it. A build never ships
                // one (tools/assemble_games.py puts modules' under modules/).
                if (PLAYER_FOLDERS.contains(name.toLowerCase(java.util.Locale.ROOT))) {
                    android.util.Log.e("recomp", "resources/" + name + " would replace the player's folder; left out");
                    continue;
                }
                File target = new File(base, name);
                removeCoreAsset(target);
                unpackCoreAssets("resources/" + name, target);
            }
            try (OutputStream out = new FileOutputStream(stamp)) {
                out.write(want.getBytes());
            }
            android.util.Log.i("recomp", "unpacked " + top.length + " resource entries into " + base);
        } catch (Exception e) {
            android.util.Log.e("recomp", "Cannot unpack the app's resources", e);
        }
    }

    /**
     * The game's on-screen control layouts, from the APK's assets to the app's
     * external files folder, where the native side reads them as
     * host_resource("controls"). A handful of small JSON files: copied when
     * missing or when the packaged size differs (an asset stream reports its
     * uncompressed length, so a size match means an unchanged layout), so an
     * updated app replaces them and an unchanged one costs a directory
     * listing. A layout this app no longer ships is deleted, so one the game
     * dropped stops working after an upgrade; the player's own edited copies
     * live in profile/controls and are never touched.
     */
    private void unpackControlLayouts() {
        // No external storage mounted: there is no data folder to unpack into,
        // and the native side stops on the same condition (host/sdl/main.cpp).
        File base = getExternalFilesDir(null);
        if (base == null)
            return;
        String[] names;
        try {
            names = getAssets().list("controls");
        } catch (Exception e) {
            return; // no assets/controls: the app ships no layouts
        }
        if (names == null)
            names = new String[0];
        File dir = new File(base, "controls");
        if (names.length > 0 && !dir.isDirectory() && !dir.mkdirs())
            return;
        int copied = 0;
        for (String name : names) {
            File target = new File(dir, name);
            try (InputStream in = getAssets().open("controls/" + name)) {
                if (target.isFile() && target.length() == in.available())
                    continue;
                try (OutputStream out = new FileOutputStream(target)) {
                    byte[] buffer = new byte[16 * 1024];
                    for (int n; (n = in.read(buffer)) > 0; )
                        out.write(buffer, 0, n);
                }
                ++copied;
            } catch (Exception e) {
                // A layout that cannot be unpacked leaves the kit's built-in
                // one in its place; the game still starts.
            }
        }
        HashSet<String> shipped = new HashSet<>(Arrays.asList(names));
        File[] unpacked = dir.listFiles();
        int removed = 0;
        if (unpacked != null) {
            for (File file : unpacked) {
                if (file.isFile() && file.getName().endsWith(".json") && !shipped.contains(file.getName())
                        && file.delete())
                    ++removed;
            }
        }
        if (copied > 0 || removed > 0)
            android.util.Log.i("recomp", "unpacked " + copied + " and removed " + removed
                    + " control layout(s) in " + dir);
    }

    /** Refresh only the app-owned core resources before native startup.
     * Same-sized edits are copied too; user mods and profiles live elsewhere.
     */
    private void unpackCoreAssets(String asset, File target) throws java.io.IOException {
        String[] children = getAssets().list(asset);
        if (children != null && children.length > 0) {
            if (!target.isDirectory() && !target.mkdirs())
                throw new java.io.IOException("Cannot create " + target);
            for (String child : children)
                unpackCoreAssets(asset + "/" + child, new File(target, child));
            HashSet<String> shipped = new HashSet<>(Arrays.asList(children));
            File[] existing = target.listFiles();
            if (existing != null)
                for (File file : existing)
                    if (!shipped.contains(file.getName()))
                        removeCoreAsset(file);
        } else if (asset.equals("mods/core")) {
            removeCoreAsset(target); // this build has no core mods
        } else {
            try (InputStream in = getAssets().open(asset);
                 OutputStream out = new FileOutputStream(target)) {
                byte[] buffer = new byte[16 * 1024];
                for (int n; (n = in.read(buffer)) > 0; )
                    out.write(buffer, 0, n);
            }
        }
    }

    private void removeCoreAsset(File target) throws java.io.IOException {
        File[] children = target.listFiles();
        if (children != null)
            for (File child : children)
                removeCoreAsset(child);
        if (target.exists() && !target.delete())
            throw new java.io.IOException("Cannot remove stale core resource " + target);
    }

    /**
     * The running game's save before the app goes to the background
     * (host/sdl/platform_ui_desktop.cpp pause_save): 0 until a game's window
     * is up. Asked here, before SDL pauses its thread, because the game saves
     * in its next frame and SDL's pause blocks that thread until the app comes
     * back; waits for the save (3 s at most).
     */
    private static volatile long sPauseSave;

    public static void setPauseSave(long fn) {
        sPauseSave = fn;
    }

    static native void nativePauseSave(long fn);

    @Override
    protected void onPause() {
        final long fn = sPauseSave;
        if (fn != 0) {
            try {
                nativePauseSave(fn);
            } catch (Throwable e) {
                android.util.Log.e("recomp", "save before pause", e);
            }
        }
        super.onPause();
    }

    @Override
    public void onBackPressed() {
        onBackKey();
    }

    /**
     * Back and Escape, whichever view holds the focus: a key Back reaches the
     * focused view before the dispatcher, and SDL's surface would hand it to
     * the game as a key it has no use for (AC_BACK); Escape on a keyboard
     * goes to a native screen, which has no keys of its own. A mouse's back
     * button stays SDL's (its right click on some devices).
     */
    @Override
    public boolean dispatchKeyEvent(android.view.KeyEvent event) {
        final int code = event.getKeyCode();
        final boolean mouse = (event.getSource() & android.view.InputDevice.SOURCE_MOUSE) ==
                              android.view.InputDevice.SOURCE_MOUSE;
        if ((code == android.view.KeyEvent.KEYCODE_BACK && !mouse) ||
            (code == android.view.KeyEvent.KEYCODE_ESCAPE && nativeScreenUp())) {
            if (event.getAction() == android.view.KeyEvent.ACTION_UP && !event.isCanceled())
                onBackKey();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    /** Whether a native screen is up (dev.recompkit.screens.NativeScreens.up). */
    private static boolean nativeScreenUp() {
        try {
            return (Boolean) Class.forName("dev.recompkit.screens.NativeScreens").getMethod("up").invoke(null);
        } catch (Exception e) {
            return false;
        }
    }

    /**
     * The system Back (the gesture, the button): a native screen's own Back
     * while one is up (dev.recompkit.screens.NativeScreens.back), else the
     * game's (and the launcher's) Escape, as on a desktop. Never the system's:
     * that would put the game in the background mid-play.
     */
    private void onBackKey() {
        try {
            Class<?> c = Class.forName("dev.recompkit.screens.NativeScreens");
            if ((Boolean) c.getMethod("back").invoke(null))
                return;
        } catch (ClassNotFoundException e) {
            // No native screens in this app.
        } catch (Exception e) {
            android.util.Log.e("recomp", "native screen back", e);
        }
        SDLActivity.onNativeKeyDown(android.view.KeyEvent.KEYCODE_ESCAPE);
        SDLActivity.onNativeKeyUp(android.view.KeyEvent.KEYCODE_ESCAPE);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus)
            hideSystemBars();
    }

    /**
     * The inner screen of a foldable, close to square. Android does not turn
     * such a screen for an app that asks for landscape: held with its longer
     * side up (2076x2152) it cuts the app's window down to a square instead,
     * with a black strip above and below. The game and the launcher lay
     * themselves out on either shape, so there no orientation is asked for.
     * window_presentation.h host_upright_screen draws the same line (6:5).
     */
    private boolean nearSquareScreen() {
        int w, h;
        if (Build.VERSION.SDK_INT >= 30) {
            android.graphics.Rect b = getWindowManager().getMaximumWindowMetrics().getBounds();
            w = b.width();
            h = b.height();
        } else {
            android.util.DisplayMetrics m = new android.util.DisplayMetrics();
            getWindowManager().getDefaultDisplay().getRealMetrics(m);
            w = m.widthPixels;
            h = m.heightPixels;
        }
        return getResources().getConfiguration().smallestScreenWidthDp >= 600
                && Math.max(w, h) * 5L <= Math.min(w, h) * 6L;
    }

    // What SDL last asked for, asked again when the device is folded or opened:
    // SDL itself asks once, for the screen the window was made on.
    private int mAskedW, mAskedH;
    private boolean mAskedResizable;
    private String mAskedHint;

    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        mAskedW = w;
        mAskedH = h;
        mAskedResizable = resizable;
        mAskedHint = hint;
        if (!sDesktop && nearSquareScreen())
            setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_FULL_USER);
        else
            super.setOrientationBis(w, h, resizable, hint);
    }

    @Override
    public void onConfigurationChanged(android.content.res.Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        if (mAskedHint != null)
            setOrientationBis(mAskedW, mAskedH, mAskedResizable, mAskedHint);
    }

    /**
     * A phone or tablet plays on the whole screen: the status and navigation
     * bars hidden, a swipe from an edge shows them for a moment. SDL's
     * fullscreen style asks with the old system UI flags, which an app drawn
     * edge to edge (Android 15 and later) no longer hides the bars with; the
     * bars come back when the app loses focus, so this runs on every return.
     * A desktop-class device keeps its window and its bars.
     */
    private void hideSystemBars() {
        if (sDesktop)
            return;
        Window window = getWindow();
        if (window == null)
            return;
        if (Build.VERSION.SDK_INT >= 30) {
            window.setDecorFitsSystemWindows(false);
            WindowInsetsController controller = window.getInsetsController();
            if (controller != null) {
                controller.hide(WindowInsets.Type.systemBars());
                controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            window.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        }
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        takeViewIntent(intent);
    }

    private static void takeViewIntent(Intent intent) {
        if (intent != null && Intent.ACTION_VIEW.equals(intent.getAction()) && intent.getData() != null)
            sViewUri = intent.getData().toString();
    }

    /** A ZIP the app was opened with ("Open with" in Files), once. */
    public static String launcherTakeViewUri() {
        String uri = sViewUri;
        sViewUri = null;
        return uri;
    }

    public static void launcherPick(int request, String suggestedName) {
        final RecompActivity a = sActivity;
        if (a == null) {
            nativePicked(request, new String[0], new String[0]);
            return;
        }
        a.runOnUiThread(() -> {
            Intent intent;
            if (request == PICK_TREE) {
                intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
            } else if (request == PICK_FILES) {
                // GOG offline installers: setup_*.exe with its .bin slices,
                // several at once, of no particular type.
                intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("*/*");
                intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
            } else if (request == CREATE_EXPORT) {
                intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("application/zip");
                intent.putExtra(Intent.EXTRA_TITLE, suggestedName);
            } else {
                intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("application/zip");
                intent.putExtra(Intent.EXTRA_MIME_TYPES,
                        new String[] {"application/zip", "application/x-zip-compressed", "application/octet-stream"});
            }
            try {
                a.startActivityForResult(intent, request);
            } catch (Exception e) {
                nativePicked(request, new String[0], new String[0]);
            }
        });
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode < PICK_TREE || requestCode > PICK_FILES) {
            super.onActivityResult(requestCode, resultCode, data);
            return;
        }
        if (requestCode == PICK_FILES && resultCode == RESULT_OK && data != null && data.getClipData() != null) {
            // Several documents: each one's URI and its name as the picker showed it.
            android.content.ClipData clip = data.getClipData();
            String[] uris = new String[clip.getItemCount()], names = new String[clip.getItemCount()];
            for (int i = 0; i < clip.getItemCount(); ++i) {
                Uri uri = clip.getItemAt(i).getUri();
                uris[i] = uri.toString();
                names[i] = displayName(uri);
            }
            nativePicked(requestCode, uris, names);
            return;
        }
        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            nativePicked(requestCode, new String[0], new String[0]);
            return;
        }
        Uri uri = data.getData();
        if (requestCode == PICK_TREE) {
            try {
                getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            } catch (SecurityException ignored) {
            }
        }
        nativePicked(requestCode, new String[] {uri.toString()}, new String[] {displayName(uri)});
    }

    static String displayName(Uri uri) {
        String name = uri.getLastPathSegment();
        try (Cursor c = sActivity.getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME},
                null, null, null)) {
            if (c != null && c.moveToFirst() && !c.isNull(0))
                name = c.getString(0);
        } catch (Exception ignored) {
        }
        return name;
    }

    /** A descriptor the caller owns, or -1. `mode` is "r" or "w". */
    public static int launcherOpenFd(String uri, String mode) {
        try {
            ParcelFileDescriptor pfd = sActivity.getContentResolver().openFileDescriptor(
                    Uri.parse(uri), mode.equals("w") ? "wt" : "r");
            return pfd == null ? -1 : pfd.detachFd();
        } catch (Exception e) {
            return -1;
        }
    }

    /**
     * Every document under a tree the player picked, as
     * "relative\tsize\tmtime\tdocumentUri\tisDirectory".
     */
    public static String[] launcherListTree(String treeUri) {
        ArrayList<String> out = new ArrayList<>();
        try {
            Uri tree = Uri.parse(treeUri);
            String rootId = DocumentsContract.getTreeDocumentId(tree);
            listChildren(sActivity.getContentResolver(), tree, rootId, "", out, 0);
        } catch (Exception e) {
            return null;
        }
        return out.toArray(new String[0]);
    }

    private static void listChildren(ContentResolver resolver, Uri tree, String parentId, String prefix,
                                     ArrayList<String> out, int depth) {
        if (depth > 16)
            return;
        Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, parentId);
        String[] columns = {DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                            DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                            DocumentsContract.Document.COLUMN_MIME_TYPE,
                            DocumentsContract.Document.COLUMN_SIZE,
                            DocumentsContract.Document.COLUMN_LAST_MODIFIED};
        try (Cursor c = resolver.query(children, columns, null, null, null)) {
            if (c == null)
                return;
            while (c.moveToNext()) {
                String id = c.getString(0);
                String name = c.getString(1);
                boolean dir = DocumentsContract.Document.MIME_TYPE_DIR.equals(c.getString(2));
                long size = c.isNull(3) ? 0 : c.getLong(3);
                long mtime = c.isNull(4) ? 0 : c.getLong(4) / 1000;
                String relative = prefix.isEmpty() ? name : prefix + "/" + name;
                Uri doc = DocumentsContract.buildDocumentUriUsingTree(tree, id);
                out.add(relative + "\t" + size + "\t" + mtime + "\t" + doc + "\t" + (dir ? 1 : 0));
                if (dir)
                    listChildren(resolver, tree, id, relative, out, depth + 1);
            }
        }
    }

    /** The import started, advanced or ended: keep the screen on and the process alive. */
    public static void launcherImportActivity(boolean active, long done, long total, String current) {
        final RecompActivity a = sActivity;
        if (a == null)
            return;
        a.runOnUiThread(() -> {
            if (active)
                a.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            else
                a.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        });
        Intent service = new Intent(a, ImportService.class);
        if (!active) {
            a.stopService(service);
            return;
        }
        service.putExtra("done", done);
        service.putExtra("total", total);
        service.putExtra("current", current);
        try {
            if (Build.VERSION.SDK_INT >= 26)
                a.startForegroundService(service);
            else
                a.startService(service);
        } catch (Exception ignored) {
            // A service the system refuses leaves an import that still runs
            // while the app is in front.
        }
        if (Build.VERSION.SDK_INT >= 33 && done == 0
                && a.checkSelfPermission("android.permission.POST_NOTIFICATIONS")
                        != android.content.pm.PackageManager.PERMISSION_GRANTED)
            a.runOnUiThread(() -> a.requestPermissions(new String[] {"android.permission.POST_NOTIFICATIONS"}, 0x5210));
    }

    public static void launcherOpenUrl(String url) {
        final RecompActivity a = sActivity;
        if (a == null)
            return;
        try {
            Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(url));
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            a.startActivity(intent);
        } catch (Exception ignored) {
        }
    }

    // -- Haptics: a light tick for on-screen control presses, and the device's
    // own motor standing in for game rumble when no controller is connected
    // (host/sdl/platform_ui_desktop.cpp calls these over JNI). ---------------

    static Vibrator sVibrator;
    // The amplitude bucket (0..15) currently driving the motor, or -1 while
    // idle: a repeat call in the same bucket leaves the running effect alone
    // instead of restarting it every frame the guest asks for the same rumble.
    static int sRumbleBucket = -1;

    private static Vibrator vibrator() {
        if (sVibrator == null) {
            final RecompActivity a = sActivity;
            if (a == null)
                return null;
            if (Build.VERSION.SDK_INT >= 31) {
                VibratorManager manager =
                        (VibratorManager) a.getSystemService(Context.VIBRATOR_MANAGER_SERVICE);
                sVibrator = manager != null ? manager.getDefaultVibrator() : null;
            } else {
                sVibrator = (Vibrator) a.getSystemService(Context.VIBRATOR_SERVICE);
            }
        }
        return sVibrator;
    }

    /** A light tap tick for an on-screen control press. */
    public static void hapticTap() {
        final RecompActivity a = sActivity;
        if (a == null)
            return;
        a.runOnUiThread(() -> a.getWindow().getDecorView()
                .performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP));
    }

    /**
     * The device's own motor, standing in for game rumble when no controller
     * is connected. `low`/`high` are the guest's low/high-frequency motor
     * strengths (0..65535, as SDL_GetGamepadRumble takes them); 0,0 stops it.
     */
    public static void deviceRumble(int low, int high) {
        final RecompActivity a = sActivity;
        final Vibrator vibrator = vibrator();
        if (a == null || vibrator == null)
            return;
        final int strength = Math.max(low, high);
        if (strength <= 0) {
            sRumbleBucket = -1;
            a.runOnUiThread(vibrator::cancel);
            return;
        }
        final int amplitude = Math.max(1, strength * 255 / 65535);
        final int bucket = amplitude / 16;
        if (bucket == sRumbleBucket)
            return;
        sRumbleBucket = bucket;
        a.runOnUiThread(() -> {
            if (vibrator.hasAmplitudeControl())
                vibrator.vibrate(VibrationEffect.createOneShot(60000, amplitude));
            else
                vibrator.vibrate(VibrationEffect.createOneShot(60000, VibrationEffect.DEFAULT_AMPLITUDE));
        });
    }

    // GOG.com (host/launcher/linux/gog.cpp): the launcher's HTTPS, its safe
    // place for the sign-in, and GOG's own sign-in page.

    /**
     * A GET of `url` with `headers` (name, value, name, value...), called
     * from the launcher's worker threads: the answer's status as four bytes
     * (big-endian, 0 when there was none) then its body, or the reason there
     * was none.
     */
    public static byte[] gogHttp(String url, String[] headers) {
        java.net.HttpURLConnection c = null;
        try {
            c = (java.net.HttpURLConnection) new java.net.URL(url).openConnection();
            c.setConnectTimeout(30000);
            c.setReadTimeout(60000);
            c.setInstanceFollowRedirects(true);
            c.setUseCaches(false);
            for (int i = 0; headers != null && i + 1 < headers.length; i += 2)
                c.setRequestProperty(headers[i], headers[i + 1]);
            int status = c.getResponseCode();
            InputStream in = status >= 400 ? c.getErrorStream() : c.getInputStream();
            java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
            out.write(new byte[] {(byte) (status >>> 24), (byte) (status >>> 16), (byte) (status >>> 8), (byte) status});
            if (in != null) {
                byte[] buf = new byte[65536];
                for (int n; (n = in.read(buf)) > 0;)
                    out.write(buf, 0, n);
                in.close();
            }
            return out.toByteArray();
        } catch (Exception e) {
            byte[] why = String.valueOf(e.getMessage() != null ? e.getMessage() : e.toString())
                    .getBytes(java.nio.charset.StandardCharsets.UTF_8);
            byte[] out = new byte[4 + why.length];
            System.arraycopy(why, 0, out, 4, why.length);
            return out;
        } finally {
            if (c != null)
                c.disconnect();
        }
    }

    private static final String GOG_KEY = "recomp.gog";

    private static File gogVaultFile() {
        RecompActivity a = sActivity;
        return a == null ? null : new File(a.getNoBackupFilesDir(), "gog-sign-in.bin");
    }

    /** The Keystore's AES key for the sign-in, made once; it never leaves the device's keystore. */
    private static javax.crypto.SecretKey gogKey() throws Exception {
        java.security.KeyStore ks = java.security.KeyStore.getInstance("AndroidKeyStore");
        ks.load(null);
        if (ks.containsAlias(GOG_KEY))
            return ((java.security.KeyStore.SecretKeyEntry) ks.getEntry(GOG_KEY, null)).getSecretKey();
        javax.crypto.KeyGenerator g = javax.crypto.KeyGenerator.getInstance(
                android.security.keystore.KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
        g.init(new android.security.keystore.KeyGenParameterSpec.Builder(GOG_KEY,
                android.security.keystore.KeyProperties.PURPOSE_ENCRYPT
                        | android.security.keystore.KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(android.security.keystore.KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(android.security.keystore.KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build());
        return g.generateKey();
    }

    /** Keeps the sign-in's tokens (a JSON object) encrypted in the app's no-backup folder. */
    public static boolean gogVaultSave(String json) {
        try {
            File f = gogVaultFile();
            if (f == null)
                return false;
            javax.crypto.Cipher c = javax.crypto.Cipher.getInstance("AES/GCM/NoPadding");
            c.init(javax.crypto.Cipher.ENCRYPT_MODE, gogKey());
            byte[] iv = c.getIV();
            byte[] sealed = c.doFinal(json.getBytes(java.nio.charset.StandardCharsets.UTF_8));
            try (FileOutputStream out = new FileOutputStream(f)) {
                out.write(iv.length);
                out.write(iv);
                out.write(sealed);
            }
            return true;
        } catch (Exception e) {
            android.util.Log.e("recomp", "GOG sign-in cannot be kept", e);
            return false;
        }
    }

    public static String gogVaultLoad() {
        try {
            File f = gogVaultFile();
            if (f == null || !f.isFile())
                return "";
            byte[] all = java.nio.file.Files.readAllBytes(f.toPath());
            int n = all[0] & 0xff;
            javax.crypto.Cipher c = javax.crypto.Cipher.getInstance("AES/GCM/NoPadding");
            c.init(javax.crypto.Cipher.DECRYPT_MODE, gogKey(),
                    new javax.crypto.spec.GCMParameterSpec(128, Arrays.copyOfRange(all, 1, 1 + n)));
            byte[] plain = c.doFinal(all, 1 + n, all.length - 1 - n);
            return new String(plain, java.nio.charset.StandardCharsets.UTF_8);
        } catch (Exception e) {
            android.util.Log.e("recomp", "GOG sign-in cannot be read", e);
            return "";
        }
    }

    public static void gogVaultErase() {
        File f = gogVaultFile();
        if (f != null)
            f.delete();
    }

    /** The launcher's Send logs (host/launcher/linux model.cpp share_logs): Logs.share. */
    public static void shareLogs() {
        final RecompActivity a = sActivity;
        if (a != null)
            Logs.share(a);
    }

    /**
     * What covers the window's edges now, in pixels: the camera's cutout and the system bars while
     * they show (left, top, right, bottom). SDL's safe area counts the edges' gestures too, which
     * a full screen launcher draws under: some 40 to 70 points of a phone's 400. Null before the
     * window is up.
     */
    public static int[] launcherInsets() {
        final RecompActivity a = sActivity;
        final WindowInsets insets =
                a == null ? null : a.getWindow().getDecorView().getRootWindowInsets();
        if (insets == null)
            return null;
        if (Build.VERSION.SDK_INT >= 30) {
            final android.graphics.Insets i = insets.getInsets(
                    WindowInsets.Type.displayCutout() | WindowInsets.Type.systemBars());
            return new int[] {i.left, i.top, i.right, i.bottom};
        }
        final android.view.DisplayCutout c = insets.getDisplayCutout();
        return c == null ? new int[4]
                         : new int[] {c.getSafeInsetLeft(), c.getSafeInsetTop(),
                                      c.getSafeInsetRight(), c.getSafeInsetBottom()};
    }

    /**
     * A character of the launcher's words no font file of its own has (Chinese), as Android draws
     * it at `size` pixels (host/launcher/linux/android_files.cpp system_glyph): its advance as a
     * float, its box's x, y, width and height as ints, then the box's coverage by rows. Null where
     * the system has no such character.
     */
    public static byte[] launcherGlyph(int cp, float size, boolean bold) {
        final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        // Simplified Chinese's shapes of the characters the CJK languages share.
        paint.setTextLocale(java.util.Locale.SIMPLIFIED_CHINESE);
        paint.setTypeface(bold ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        paint.setTextSize(size);
        final String s = new String(Character.toChars(cp));
        if (!paint.hasGlyph(s))
            return null;
        final Rect box = new Rect();
        paint.getTextBounds(s, 0, s.length(), box);
        final int w = Math.max(0, box.width()), h = Math.max(0, box.height());
        final ByteBuffer out = ByteBuffer.allocate(20 + w * h).order(ByteOrder.nativeOrder());
        out.putFloat(paint.measureText(s)).putInt(box.left).putInt(box.top).putInt(w).putInt(h);
        if (w > 0 && h > 0) {
            final Bitmap bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ALPHA_8);
            new Canvas(bitmap).drawText(s, -box.left, -box.top, paint);
            final int row = bitmap.getRowBytes(); // may be wider than the box
            final ByteBuffer px = ByteBuffer.allocate(row * h);
            bitmap.copyPixelsToBuffer(px);
            for (int y = 0; y < h; ++y)
                out.put(px.array(), y * row, w);
            bitmap.recycle();
        }
        return out.array();
    }

    // ---- the control panel (ControlPanelView) ---------------------------------

    private static ControlPanelView sPanel;
    private static ControlPanelView.Art sPanelArt;
    private static boolean sPanelArtLooked;
    private static String sPanelDoc = "";

    /** The host's press function for the panel up (the app's or a game module's). */
    private static volatile long sPanelPress;

    static native void nativePanelPress(long fn, int step, String id);

    /** A press on the panel: a RECOMP_CAMERA_* step, or 0 and a command's id. */
    static void panelPress(int step, String id) {
        long fn = sPanelPress;
        if (fn != 0)
            nativePanelPress(fn, step, id);
    }

    /**
     * The control panel (host/sdl/platform_ui_desktop.cpp
     * platform_ui_control_panel): `json` its cells and place, "" to hide it.
     * Built anew when they change; its order and folding are kept here.
     */
    public static void controlPanel(String json, long press) {
        final RecompActivity a = sActivity;
        if (a == null)
            return;
        if (press != 0)
            sPanelPress = press;
        a.runOnUiThread(() -> a.showPanel(json));
    }

    public static void controlPanelActive(String ids) {
        final RecompActivity a = sActivity;
        if (a == null)
            return;
        a.runOnUiThread(() -> {
            if (sPanel != null)
                sPanel.setActive(ids);
        });
    }

    private void showPanel(String json) {
        sPanelDoc = json == null ? "" : json;
        final ControlPanelView old = sPanel;
        sPanel = null;
        if (old != null)
            old.animate().alpha(0).setDuration(180).withEndAction(() -> {
                if (old.getParent() != null)
                    ((android.view.ViewGroup) old.getParent()).removeView(old);
            }).start();
        if (sPanelDoc.isEmpty() || mLayout == null)
            return;
        if (!sPanelArtLooked) {
            sPanelArtLooked = true;
            File files = getExternalFilesDir(null);
            if (files != null)
                sPanelArt = ControlPanelView.Art.load(new File(files, "touch-ui/camera-panel"));
        }
        if (sPanelArt == null)
            return;
        try {
            org.json.JSONObject doc = new org.json.JSONObject(sPanelDoc);
            ControlPanelView v = new ControlPanelView(this, sPanelArt, doc,
                getSharedPreferences("control-panel", MODE_PRIVATE), () -> showPanel(sPanelDoc));
            final float dp = getResources().getDisplayMetrics().density;
            android.widget.RelativeLayout.LayoutParams lp =
                new android.widget.RelativeLayout.LayoutParams(v.widthPx(), v.heightPx());
            lp.leftMargin = Math.round((float) doc.optDouble("x") * dp) - v.overLeftPx();
            lp.topMargin = Math.round((float) doc.optDouble("y") * dp);
            // Right over the game's picture, under a native screen.
            int at = mSurface != null ? mLayout.indexOfChild(mSurface) + 1 : 0;
            mLayout.addView(v, Math.max(0, Math.min(at, mLayout.getChildCount())), lp);
            v.setAlpha(old != null ? 1 : 0);
            if (old == null)
                v.animate().alpha(1).setDuration(180).start();
            sPanel = v;
        } catch (Exception e) {
            android.util.Log.e("recomp", "[panel] not built", e);
        }
    }

    /** The game's command function for the native screen up (platform_ui_native_screen). */
    private static volatile long sScreenCommand;

    static native void nativeScreenCommand(long fn, String json);

    /**
     * The game's screens drawn natively (host/sdl/platform_ui_desktop.cpp
     * platform_ui_native_screen): `state` is the screen's JSON document, or
     * null to hide them. The views are the game's (native-screens/android in
     * its repository): dev.recompkit.screens.NativeScreens, show(Activity,
     * ViewGroup, String) and hide(), found by name, so an app without them
     * has none.
     */
    public static void nativeScreen(String state, long command) {
        final RecompActivity a = sActivity;
        if (a == null)
            return;
        if (command != 0)
            sScreenCommand = command;
        a.runOnUiThread(() -> {
            try {
                Class<?> c = Class.forName("dev.recompkit.screens.NativeScreens");
                if (state == null) {
                    c.getMethod("hide").invoke(null);
                    // The screen's view held the focus: the keys go back to the game.
                    if (mSurface != null)
                        mSurface.requestFocus();
                } else
                    c.getMethod("show", android.app.Activity.class, android.view.ViewGroup.class, String.class)
                            .invoke(null, a, mLayout, state);
            } catch (ClassNotFoundException e) {
                // No native screens in this app.
            } catch (Exception e) {
                android.util.Log.e("recomp", "native screen", e);
            }
        });
    }

    /** A native screen's command ({"do": ...}) to the game. */
    public static void screenCommand(String json) {
        long fn = sScreenCommand;
        if (fn != 0)
            nativeScreenCommand(fn, json);
    }

    private static SplitRingView sRing;

    /**
     * The split ring over the game (host/sdl/platform_ui_desktop.cpp
     * platform_ui_split_ring): hidden, or centred on (x, y) in the window's
     * pixels and filled to `progress`. The host calls it only when that
     * changes; a full ring answers with the device's tick.
     */
    public static void splitRing(boolean visible, float x, float y, float progress) {
        final RecompActivity a = sActivity;
        if (a == null)
            return;
        a.runOnUiThread(() -> {
            if (sRing == null) {
                if (!visible || mLayout == null)
                    return;
                sRing = new SplitRingView(a);
                int d = Math.round(SplitRingView.SIZE * a.getResources().getDisplayMetrics().density);
                mLayout.addView(sRing, new android.widget.RelativeLayout.LayoutParams(d, d));
            }
            if (!visible) {
                sRing.setVisibility(View.GONE);
                sRing.setProgress(0);
                return;
            }
            float half = sRing.getLayoutParams().width / 2f;
            sRing.setTranslationX(x - half);
            sRing.setTranslationY(y - half);
            sRing.bringToFront();
            sRing.setVisibility(View.VISIBLE);
            if (sRing.setProgress(progress))
                hapticTap();
        });
    }

    /** Shows GOG's sign-in page; the code comes back through nativeGogCode. */
    public static void gogSignIn(String url) {
        final RecompActivity a = sActivity;
        if (a == null)
            return;
        a.runOnUiThread(() -> {
            Intent i = new Intent(a, GogSignInActivity.class);
            i.putExtra(GogSignInActivity.EXTRA_URL, url);
            a.startActivity(i);
        });
    }
}
