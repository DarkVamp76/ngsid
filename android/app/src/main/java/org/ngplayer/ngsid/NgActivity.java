package org.ngplayer.ngsid;

import android.content.ClipData;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.provider.OpenableColumns;
import android.view.View;
import android.view.WindowInsets;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.ArrayList;
import org.libsdl.app.SDLActivity;

/** ngSid: SDL does the window, the audio and the input; the player itself is native (libmain.so).
 *  Here: the safe-area insets and the system file dialog (called from android_glue.c). */
public class NgActivity extends SDLActivity {
    private static final int REQ_PICK = 4711;

    @Override protected void onCreate(android.os.Bundle b) {
        super.onCreate(b);
        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission("android.permission.POST_NOTIFICATIONS") != android.content.pm.PackageManager.PERMISSION_GRANTED)
            requestPermissions(new String[] { "android.permission.POST_NOTIFICATIONS" }, 7);      /* the media notification (lock screen controls) */
    }

    /** The media notification (foreground service): title, artist, album, playing, position and length in ms. */
    public void mediaUpdate(String title, String artist, String album, boolean playing, long pos, long dur) {
        Intent i = new Intent(this, NgService.class).setAction("update").putExtra("title", title).putExtra("artist", artist)
            .putExtra("album", album).putExtra("playing", playing).putExtra("pos", pos).putExtra("dur", dur);
        try { if (Build.VERSION.SDK_INT >= 26) startForegroundService(i); else startService(i); } catch (Throwable t) { }
    }

    /** A command of the notification or the headset: 0 play, 1 pause, 2 next, 3 previous, -1 none. */
    public int mediaPoll() { Integer c = NgService.cmds.poll(); return c == null ? -1 : c; }

    /** HTTP(S) GET into a file (the downloads of the Mod Archive, called from native threads): 0 ok, 22 HTTP error, -1 other. */
    public static int httpGet(String url, String path, int timeoutS) {
        long end = System.currentTimeMillis() + (timeoutS > 0 ? timeoutS : 30) * 1000L;
        try {
            for (int hop = 0; hop < 6; hop++) {
                java.net.HttpURLConnection c = (java.net.HttpURLConnection) new java.net.URL(url).openConnection();
                c.setInstanceFollowRedirects(false);
                c.setConnectTimeout(8000);
                int left = (int) (end - System.currentTimeMillis());
                if (left <= 0) return -1;
                c.setReadTimeout(left);
                c.setRequestProperty("User-Agent", "ngSid/0.1");
                int code = c.getResponseCode();
                if (code >= 300 && code < 400 && c.getHeaderField("Location") != null) {
                    url = new java.net.URL(new java.net.URL(url), c.getHeaderField("Location")).toString(); c.disconnect(); continue;
                }
                if (code >= 400) { c.disconnect(); return 22; }
                try (InputStream in = c.getInputStream(); FileOutputStream out = new FileOutputStream(path)) {
                    byte[] b = new byte[65536]; int n;
                    while ((n = in.read(b)) > 0) { if (System.currentTimeMillis() > end) { c.disconnect(); new File(path).delete(); return -1; } out.write(b, 0, n); }
                }
                c.disconnect();
                return 0;
            }
        } catch (Throwable t) { new File(path).delete(); }
        return -1;
    }

    /** HTTP(S) GET into memory (the HVSC lists, song lengths): the body, or null on an error or when it is larger than max bytes. */
    public static byte[] httpGetBytes(String url, int timeoutS, int max) {
        long end = System.currentTimeMillis() + (timeoutS > 0 ? timeoutS : 30) * 1000L;
        try {
            for (int hop = 0; hop < 6; hop++) {
                java.net.HttpURLConnection c = (java.net.HttpURLConnection) new java.net.URL(url).openConnection();
                c.setInstanceFollowRedirects(false);
                c.setConnectTimeout(8000);
                int left = (int) (end - System.currentTimeMillis());
                if (left <= 0) return null;
                c.setReadTimeout(left);
                c.setRequestProperty("User-Agent", "ngSid/0.1 (+https://ngsid.org)");
                int code = c.getResponseCode();
                if (code >= 300 && code < 400 && c.getHeaderField("Location") != null) {
                    url = new java.net.URL(new java.net.URL(url), c.getHeaderField("Location")).toString(); c.disconnect(); continue;
                }
                if (code >= 400) { c.disconnect(); return null; }
                java.io.ByteArrayOutputStream bo = new java.io.ByteArrayOutputStream();
                try (InputStream in = c.getInputStream()) {
                    byte[] b = new byte[65536]; int n;
                    while ((n = in.read(b)) > 0) { if (System.currentTimeMillis() > end || bo.size() + n > max) { c.disconnect(); return null; } bo.write(b, 0, n); }
                }
                c.disconnect();
                return bo.toByteArray();
            }
        } catch (Throwable t) { }
        return null;
    }

    @Override protected void onDestroy() { stopService(new Intent(this, NgService.class)); super.onDestroy(); }

    @Override protected String[] getLibraries() { return new String[] { "SDL2", "main" }; }

    /** {left, top, right, bottom} in pixels: system bars and display cutout (the window runs edge to edge). */
    public int[] getInsets() {
        int[] r = new int[4];
        try {
            View v = getWindow().getDecorView();
            WindowInsets wi = v.getRootWindowInsets();
            if (wi == null) return r;
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets in = wi.getInsetsIgnoringVisibility(
                    WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                r[0] = in.left; r[1] = in.top; r[2] = in.right; r[3] = in.bottom;
            } else {
                r[0] = wi.getSystemWindowInsetLeft(); r[1] = wi.getSystemWindowInsetTop();
                r[2] = wi.getSystemWindowInsetRight(); r[3] = wi.getSystemWindowInsetBottom();
            }
        } catch (Throwable t) { }
        return r;
    }

    /** The system file dialog (several files); the picked files are copied into the music folder, then announced as drops. */
    public void pickFiles() {
        runOnUiThread(new Runnable() { public void run() {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType("*/*");
            i.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
            try { startActivityForResult(i, REQ_PICK); } catch (Throwable t) { }
        } });
    }

    @Override protected void onActivityResult(int req, int res, Intent data) {
        if (req != REQ_PICK) { super.onActivityResult(req, res, data); return; }
        if (res != RESULT_OK || data == null) return;
        final ArrayList<Uri> uris = new ArrayList<Uri>();
        ClipData cd = data.getClipData();
        if (cd != null) { for (int k = 0; k < cd.getItemCount(); k++) uris.add(cd.getItemAt(k).getUri()); }
        else if (data.getData() != null) uris.add(data.getData());
        new Thread(new Runnable() { public void run() {
            File dir = new File(getExternalFilesDir(null) != null ? getExternalFilesDir(null) : getFilesDir(), "Music");
            dir.mkdirs();
            for (Uri u : uris) {
                String name = null;
                try (Cursor c = getContentResolver().query(u, null, null, null, null)) {
                    if (c != null && c.moveToFirst()) { int ix = c.getColumnIndex(OpenableColumns.DISPLAY_NAME); if (ix >= 0) name = c.getString(ix); }
                } catch (Throwable t) { }
                if (name == null || name.isEmpty()) name = u.getLastPathSegment();
                if (name == null) continue;
                name = name.replace('/', '_');
                File f = new File(dir, name);
                try (InputStream in = getContentResolver().openInputStream(u); FileOutputStream out = new FileOutputStream(f)) {
                    byte[] b = new byte[65536]; int n;
                    while ((n = in.read(b)) > 0) out.write(b, 0, n);
                } catch (Throwable t) { f.delete(); continue; }
                SDLActivity.onNativeDropFile(f.getAbsolutePath());
            }
        } }).start();
    }
}
