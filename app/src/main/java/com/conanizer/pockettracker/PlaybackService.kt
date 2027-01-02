package com.conanizer.pockettracker

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.ServiceInfo
import android.graphics.drawable.Icon
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.media.MediaMetadata
import android.media.session.MediaSession
import android.media.session.PlaybackState
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.PowerManager
import android.util.Log
import androidx.core.app.ServiceCompat
import androidx.core.content.ContextCompat

/**
 * Makes a playing song the phone's media: up from the moment the transport starts until it stops, with a
 * media session, its notification, the audio focus and a wake lock. Nothing stays after STOP.
 * The sound itself is native's. The control's buttons ask the native loop ([nativeMediaRequest]), which
 * does what START does. Everything here runs on the main thread.
 */
class PlaybackService : Service() {

    private lateinit var session: MediaSession
    private var focus: AudioFocusRequest? = null
    private var wakeLock: PowerManager.WakeLock? = null
    private var watchingPlug = false

    // Headphones pulled out or a speaker gone: stop, as media players do, and do not play aloud.
    private val unplugged = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) = nativeMediaRequest(false)
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        session = MediaSession(this, "playback")
        session.setCallback(object : MediaSession.Callback() {
            override fun onPlay() = nativeMediaRequest(true)
            // The tracker has no pause: pause is STOP.
            override fun onPause() = nativeMediaRequest(false)
            override fun onStop() = nativeMediaRequest(false)
        }, Handler(Looper.getMainLooper()))
        session.setMetadata(
            MediaMetadata.Builder().putString(MediaMetadata.METADATA_KEY_TITLE, getString(R.string.app_name)).build()
        )
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) {
            nativeMediaRequest(false)
            if (running == null) stopSelf()
            return START_NOT_STICKY
        }
        // First, also for a song that has already stopped: Android ends an app whose
        // startForegroundService is not answered by startForeground.
        try {
            ServiceCompat.startForeground(
                this, NOTIFICATION_ID, notification(),
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q)
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK else 0
            )
        } catch (e: Exception) {
            Log.w(TAG, "playback service refused: $e")
            stopSelf()
            return START_NOT_STICKY
        }
        running = this
        if (wanted) begin() else end()
        // Not sticky: a song does not survive the process, so a restart would show a dead notification.
        return START_NOT_STICKY
    }

    // Swiped from the recent apps.
    override fun onTaskRemoved(rootIntent: Intent?) {
        nativeMediaRequest(false)
        end()
    }

    override fun onDestroy() {
        release()
        session.release()
    }

    private fun begin() {
        if (focus == null && !takeFocus()) {
            nativeMediaRequest(false)   // a call has the sound
            return
        }
        if (wakeLock == null) {
            wakeLock = getSystemService(PowerManager::class.java)
                .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "pockettracker:playback")
                .apply { setReferenceCounted(false); acquire() }
        }
        session.setPlaybackState(
            PlaybackState.Builder()
                .setActions(PlaybackState.ACTION_PLAY or PlaybackState.ACTION_PAUSE or
                            PlaybackState.ACTION_PLAY_PAUSE or PlaybackState.ACTION_STOP)
                .setState(PlaybackState.STATE_PLAYING, PlaybackState.PLAYBACK_POSITION_UNKNOWN, 1f)
                .build()
        )
        if (!watchingPlug) {
            ContextCompat.registerReceiver(this, unplugged, IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY),
                                           ContextCompat.RECEIVER_NOT_EXPORTED)
            watchingPlug = true
        }
        session.isActive = true
        nativeSetServiceStarted(true)
    }

    // A short duck (a notification sound) is Android's work. A call or another player stops the song.
    private fun takeFocus(): Boolean {
        val request = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setAudioAttributes(
                AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_MEDIA)
                    .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                    .build()
            )
            .setOnAudioFocusChangeListener({ change ->
                if (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) {
                    nativeMediaRequest(false)
                }
            }, Handler(Looper.getMainLooper()))
            .build()
        val result = getSystemService(AudioManager::class.java).requestAudioFocus(request)
        if (result != AudioManager.AUDIOFOCUS_REQUEST_GRANTED) return false
        focus = request
        return true
    }

    private fun release() {
        if (running === this) running = null
        nativeSetServiceStarted(false)
        session.isActive = false
        if (watchingPlug) {
            unregisterReceiver(unplugged)
            watchingPlug = false
        }
        focus?.let { getSystemService(AudioManager::class.java).abandonAudioFocusRequest(it) }
        focus = null
        wakeLock?.release()
        wakeLock = null
    }

    private fun end() {
        release()
        ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE)
        stopSelf()
    }

    private fun notification(): Notification {
        getSystemService(NotificationManager::class.java).createNotificationChannel(
            NotificationChannel(CHANNEL_ID, getString(R.string.playback_channel),
                                NotificationManager.IMPORTANCE_LOW)
        )
        val open = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
        )
        val stop = PendingIntent.getService(
            this, 1, Intent(this, PlaybackService::class.java).setAction(ACTION_STOP),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
        )
        return Notification.Builder(this, CHANNEL_ID)
            .setSmallIcon(R.drawable.ic_notification_play)
            .setContentTitle(getString(R.string.app_name))
            .setContentText(getString(R.string.playback_playing))
            .setContentIntent(open)
            .addAction(
                Notification.Action.Builder(
                    Icon.createWithResource(this, android.R.drawable.ic_media_pause),
                    getString(R.string.playback_stop), stop
                ).build()
            )
            .setStyle(Notification.MediaStyle().setMediaSession(session.sessionToken).setShowActionsInCompactView(0))
            .setVisibility(Notification.VISIBILITY_PUBLIC)
            .setOngoing(true)
            .build()
    }

    companion object {
        private const val TAG             = "PlaybackService"
        private const val CHANNEL_ID      = "playback"
        private const val NOTIFICATION_ID = 1
        private const val ACTION_STOP     = "com.conanizer.pockettracker.STOP"

        private var wanted = false                     // the transport runs
        private var running: PlaybackService? = null   // in the foreground

        /** The transport started or stopped. */
        fun setPlaying(context: Context, playing: Boolean) {
            wanted = playing
            val service = running
            if (!playing) {
                service?.end()   // one still starting ends itself in onStartCommand
            } else if (service != null) {
                service.begin()
            } else {
                try {
                    ContextCompat.startForegroundService(context, Intent(context, PlaybackService::class.java))
                } catch (e: Exception) {
                    // Android 12+ refuses a start from the background (a MIDI clock's START off the screen).
                    Log.w(TAG, "playback service refused: $e")
                }
            }
        }

        /** Native: is the service up, so that a song may go on off the screen. */
        @JvmStatic external fun nativeSetServiceStarted(started: Boolean)

        /** Native: the loop does what START does on its next tick, if it goes this way. */
        @JvmStatic external fun nativeMediaRequest(play: Boolean)
    }
}
