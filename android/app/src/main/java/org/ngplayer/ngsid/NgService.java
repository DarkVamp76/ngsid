package org.ngplayer.ngsid;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.media.MediaMetadata;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.os.Build;
import android.os.IBinder;
import java.util.concurrent.ConcurrentLinkedQueue;

/** Foreground service of the player: keeps the process (and the sound) alive with the screen off or the app in the background,
 *  and shows the media notification with the lock screen controls. Commands go to a queue that the native code polls:
 *  0 play, 1 pause, 2 next, 3 previous. */
public class NgService extends Service {
    static final ConcurrentLinkedQueue<Integer> cmds = new ConcurrentLinkedQueue<Integer>();
    private static final String CH = "ngsid_playback";
    private MediaSession session;
    private boolean fg;

    @Override public IBinder onBind(Intent i) { return null; }

    @Override public void onCreate() {
        super.onCreate();
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (Build.VERSION.SDK_INT >= 26) nm.createNotificationChannel(new NotificationChannel(CH, "Playback", NotificationManager.IMPORTANCE_LOW));
        session = new MediaSession(this, "ngSid");
        session.setCallback(new MediaSession.Callback() {
            @Override public void onPlay() { cmds.add(0); }
            @Override public void onPause() { cmds.add(1); }
            @Override public void onSkipToNext() { cmds.add(2); }
            @Override public void onSkipToPrevious() { cmds.add(3); }
        });
        session.setActive(true);
    }

    @Override public int onStartCommand(Intent in, int flags, int startId) {
        if (in == null) { stopSelf(); return START_NOT_STICKY; }
        String act = in.getAction();
        if ("cmd".equals(act)) { cmds.add(in.getIntExtra("c", 1)); return START_NOT_STICKY; }
        if ("stop".equals(act)) { stopForeground(true); fg = false; stopSelf(); return START_NOT_STICKY; }
        String title = in.getStringExtra("title"), artist = in.getStringExtra("artist"), album = in.getStringExtra("album");
        boolean playing = in.getBooleanExtra("playing", false);
        long pos = in.getLongExtra("pos", 0), dur = in.getLongExtra("dur", 0);
        session.setMetadata(new MediaMetadata.Builder()
            .putString(MediaMetadata.METADATA_KEY_TITLE, title).putString(MediaMetadata.METADATA_KEY_ARTIST, artist)
            .putString(MediaMetadata.METADATA_KEY_ALBUM, album).putLong(MediaMetadata.METADATA_KEY_DURATION, dur).build());
        session.setPlaybackState(new PlaybackState.Builder()
            .setActions(PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE | PlaybackState.ACTION_PLAY_PAUSE
                      | PlaybackState.ACTION_SKIP_TO_NEXT | PlaybackState.ACTION_SKIP_TO_PREVIOUS)
            .setState(playing ? PlaybackState.STATE_PLAYING : PlaybackState.STATE_PAUSED, pos, playing ? 1f : 0f).build());
        Notification n = build(title, artist, album, playing);
        if (!fg) {
            if (Build.VERSION.SDK_INT >= 29) startForeground(1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
            else startForeground(1, n);
            fg = true;
        } else ((NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE)).notify(1, n);
        return START_NOT_STICKY;
    }

    private PendingIntent act(int code, int c) {
        Intent i = new Intent(this, NgService.class).setAction("cmd").putExtra("c", c);
        return PendingIntent.getService(this, code, i, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    }

    private Notification build(String title, String artist, String album, boolean playing) {
        Notification.Builder b = Build.VERSION.SDK_INT >= 26 ? new Notification.Builder(this, CH) : new Notification.Builder(this);
        Intent open = new Intent(this, NgActivity.class).setFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_CLEAR_TOP);
        b.setSmallIcon(android.R.drawable.ic_media_play).setContentTitle(title).setContentText(artist).setSubText(album)
         .setContentIntent(PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT))
         .setOngoing(playing).setVisibility(Notification.VISIBILITY_PUBLIC)
         .addAction(android.R.drawable.ic_media_previous, "Previous", act(3, 3))
         .addAction(playing ? android.R.drawable.ic_media_pause : android.R.drawable.ic_media_play, playing ? "Pause" : "Play", act(playing ? 1 : 0, playing ? 1 : 0))
         .addAction(android.R.drawable.ic_media_next, "Next", act(2, 2))
         .setStyle(new Notification.MediaStyle().setMediaSession(session.getSessionToken()).setShowActionsInCompactView(0, 1, 2));
        return b.build();
    }

    @Override public void onDestroy() { if (session != null) { session.setActive(false); session.release(); } super.onDestroy(); }
}
