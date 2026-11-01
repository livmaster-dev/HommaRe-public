package dev.recompkit;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.content.pm.FeatureInfo;
import android.content.pm.PackageInfo;
import android.net.Uri;
import android.os.Build;
import android.util.DisplayMetrics;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.FileWriter;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.PrintWriter;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Collections;
import java.util.Date;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.TreeSet;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * The logs a player sends with a report: the folder the host writes its runs
 * to (<the app's files>/Logs/host-<start>.log, host/sdl/platform_ui_desktop.cpp),
 * what the host's log cannot hold (how the runs before ended, a Java
 * exception), and the archive the share sheet sends. No SDL and no game here:
 * LogsActivity (the app icon's Send logs shortcut) uses it when the game
 * crashes before the launcher is up.
 */
final class Logs {
    private Logs() {}

    static File dir(Context context) {
        File files = context.getExternalFilesDir(null);
        if (files == null)
            return null;
        File dir = new File(files, "Logs");
        dir.mkdirs();
        return dir;
    }

    /**
     * How the runs before this one ended, as the system kept it (Android 11
     * and later: a native crash's tombstone, an ANR's traces), and a Java
     * exception of this run as it happens.
     */
    static void recordCrashes(Context context) {
        final File dir = dir(context);
        if (dir == null)
            return;
        final Thread.UncaughtExceptionHandler before = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, e) -> {
            try (PrintWriter w = new PrintWriter(
                    new FileWriter(new File(dir, "java-" + stamp(System.currentTimeMillis()) + ".txt")))) {
                w.println("Thread " + thread.getName());
                e.printStackTrace(w);
            } catch (Exception ignored) {
            }
            if (before != null)
                before.uncaughtException(thread, e);
        });
        if (Build.VERSION.SDK_INT < 30)
            return;
        try {
            ActivityManager am = context.getSystemService(ActivityManager.class);
            List<ApplicationExitInfo> exits = am.getHistoricalProcessExitReasons(null, 0, 8);
            StringBuilder text = new StringBuilder();
            for (ApplicationExitInfo x : exits) {
                text.append(stamp(x.getTimestamp())).append("  reason ").append(x.getReason())
                    .append(" status ").append(x.getStatus()).append(" importance ")
                    .append(x.getImportance()).append("  ").append(x.getDescription()).append('\n');
                final int reason = x.getReason();
                final String kind = reason == ApplicationExitInfo.REASON_CRASH_NATIVE ? "tombstone"
                                    : reason == ApplicationExitInfo.REASON_ANR ? "anr" : null;
                if (kind == null)
                    continue;
                File out = new File(dir, kind + "-" + stamp(x.getTimestamp())
                                         + (kind.equals("anr") ? ".txt" : ".pb"));
                if (out.exists())
                    continue;
                try (InputStream in = x.getTraceInputStream()) {
                    if (in != null)
                        copy(in, out);
                } catch (Exception ignored) {
                }
            }
            try (OutputStream o = new FileOutputStream(new File(dir, "exits.txt"))) {
                o.write(text.toString().getBytes("UTF-8"));
            }
        } catch (Exception e) {
            android.util.Log.e("recomp", "exit reasons", e);
        }
        // The crash files of old runs go, as old runs do.
        File[] old = dir.listFiles((d, name) -> !name.startsWith("host-") && !name.equals("exits.txt"));
        if (old != null && old.length > 10) {
            Arrays.sort(old, (a, b) -> Long.compare(b.lastModified(), a.lastModified()));
            for (int i = 10; i < old.length; ++i)
                old[i].delete();
        }
    }

    /**
     * The newest runs' logs, how the runs before ended and the device, zipped
     * in the cache and handed to the system's share sheet (LogsProvider serves
     * it). `done` runs on the activity's thread once the sheet is up (or the
     * archive could not be made).
     */
    static void share(final Activity a, final Runnable done) {
        new Thread(() -> {
            File zip = null;
            try {
                zip = zip(a);
            } catch (Exception e) {
                android.util.Log.e("recomp", "share logs", e);
            }
            final File made = zip;
            a.runOnUiThread(() -> {
                if (made != null) {
                    Uri uri = Uri.parse("content://" + a.getPackageName() + ".logs/" + made.getName());
                    Intent send = new Intent(Intent.ACTION_SEND)
                        .setType("application/zip")
                        .putExtra(Intent.EXTRA_STREAM, uri)
                        .putExtra(Intent.EXTRA_SUBJECT, made.getName())
                        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                    send.setClipData(ClipData.newRawUri(made.getName(), uri));
                    a.startActivity(Intent.createChooser(send, null)
                                        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION));
                }
                if (done != null)
                    done.run();
            });
        }, "share-logs").start();
    }

    static void share(Activity a) {
        share(a, null);
    }

    private static File zip(Context context) throws IOException {
        File out = LogsProvider.folder(context);
        out.mkdirs();
        File[] stale = out.listFiles();
        if (stale != null)
            for (File f : stale)
                f.delete();
        File zip = new File(out, "HommaRe-logs-" + stamp(System.currentTimeMillis()) + ".zip");
        File dir = dir(context);
        File[] files = dir == null ? null : dir.listFiles();
        if (files == null)
            files = new File[0];
        // The newest three runs (every part of each) and every crash file.
        TreeSet<String> runs = new TreeSet<>(Collections.reverseOrder());
        for (File f : files)
            if (f.getName().startsWith("host-"))
                runs.add(run(f.getName()));
        Set<String> wanted = new HashSet<>();
        for (String r : runs) {
            if (wanted.size() == 3)
                break;
            wanted.add(r);
        }
        try (ZipOutputStream z = new ZipOutputStream(new FileOutputStream(zip))) {
            z.putNextEntry(new ZipEntry("device.txt"));
            z.write(device(context).getBytes("UTF-8"));
            z.closeEntry();
            byte[] buf = new byte[65536];
            for (File f : files) {
                String name = f.getName();
                if (name.startsWith("host-") && !wanted.contains(run(name)))
                    continue;
                z.putNextEntry(new ZipEntry(name));
                try (InputStream in = new FileInputStream(f)) {
                    int n;
                    while ((n = in.read(buf)) > 0)
                        z.write(buf, 0, n);
                }
                z.closeEntry();
            }
        }
        return zip;
    }

    /** A host log's run: its name up to the first dot (host-<start>). */
    private static String run(String name) {
        int dot = name.indexOf('.');
        return dot < 0 ? name : name.substring(0, dot);
    }

    private static String device(Context context) {
        StringBuilder t = new StringBuilder();
        t.append("Device: ").append(Build.MANUFACTURER).append(' ').append(Build.MODEL)
            .append(" (").append(Build.DEVICE).append(")\n");
        t.append("Android: ").append(Build.VERSION.RELEASE).append(" (API ").append(Build.VERSION.SDK_INT)
            .append(")\n");
        if (Build.VERSION.SDK_INT >= 31)
            t.append("SoC: ").append(Build.SOC_MANUFACTURER).append(' ').append(Build.SOC_MODEL).append('\n');
        t.append("ABIs: ").append(Arrays.toString(Build.SUPPORTED_ABIS)).append('\n');
        try {
            PackageInfo p = context.getPackageManager().getPackageInfo(context.getPackageName(), 0);
            t.append("App: ").append(p.versionName).append(" (")
                .append(Build.VERSION.SDK_INT >= 28 ? p.getLongVersionCode() : p.versionCode).append(")\n");
        } catch (Exception ignored) {
        }
        for (FeatureInfo f : context.getPackageManager().getSystemAvailableFeatures())
            if (f.name != null && f.name.startsWith("android.hardware.vulkan"))
                t.append(f.name).append(": 0x").append(Integer.toHexString(f.version)).append('\n');
        DisplayMetrics m = context.getResources().getDisplayMetrics();
        t.append("Display: ").append(m.widthPixels).append('x').append(m.heightPixels).append(" @ ")
            .append(m.densityDpi).append(" dpi\n");
        ActivityManager.MemoryInfo mem = new ActivityManager.MemoryInfo();
        context.getSystemService(ActivityManager.class).getMemoryInfo(mem);
        t.append("Memory: ").append(mem.totalMem >> 20).append(" MB\n");
        return t.toString();
    }

    private static String stamp(long ms) {
        return new SimpleDateFormat("yyyy-MM-dd_HHmmss", Locale.ROOT).format(new Date(ms));
    }

    private static void copy(InputStream in, File out) throws IOException {
        try (OutputStream o = new FileOutputStream(out)) {
            byte[] buf = new byte[65536];
            int n;
            while ((n = in.read(buf)) > 0)
                o.write(buf, 0, n);
        }
    }
}
