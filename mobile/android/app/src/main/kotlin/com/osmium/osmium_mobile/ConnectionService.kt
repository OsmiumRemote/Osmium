package com.osmium.osmium_mobile

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.graphics.drawable.Icon
import android.media.MediaMetadata
import android.media.session.MediaSession
import android.media.session.PlaybackState
import android.os.Build
import android.os.Bundle
import android.os.IBinder
import android.os.PowerManager
import android.util.Log
import androidx.core.app.ServiceCompat
import java.util.UUID

class ConnectionService : Service() {
    private class RemotePlayback(
        val sessionId: String,
        val disconnect: (String) -> Unit
    ) {
        val stopAction = "com.osmium.mobile.STOP_REMOTE_SESSION.${UUID.randomUUID()}"
    }

    companion object {
        private const val CHANNEL_ID = "osmium_connection"
        private const val NOTIFICATION_ID = 1842
        private const val DISCONNECT_ICON = android.R.drawable.ic_menu_close_clear_cancel
        private var service: ConnectionService? = null
        private var starting = false
        private var keepOnline = false
        private var remoteSession = false
        private var activityVisible = false
        private var remotePlayback: RemotePlayback? = null

        fun update(context: Context, enabled: Boolean, sessionActive: Boolean): Boolean {
            keepOnline = enabled
            remoteSession = sessionActive
            if (!enabled || !sessionActive) remotePlayback = null
            service?.let { active ->
                if (enabled) {
                    return active.publishNotification()
                } else {
                    active.releaseMediaSession()
                    active.releaseWakeLock()
                    active.stopSelf()
                }
                return true
            }
            if (!enabled || starting) return true
            return try {
                context.startForegroundService(Intent(context, ConnectionService::class.java))
                starting = true
                true
            } catch (error: IllegalStateException) {
                Log.w("OsmiumConnection", "Unable to start connection service", error)
                false
            } catch (error: SecurityException) {
                Log.w("OsmiumConnection", "Unable to start connection service", error)
                false
            }
        }

        fun setActivityVisible(visible: Boolean) {
            if (activityVisible == visible) return
            activityVisible = visible
            if (keepOnline && remotePlayback != null) service?.publishNotification()
        }

        fun setRemotePlayback(sessionId: String, active: Boolean, disconnect: (String) -> Unit) {
            if (active) {
                if (!remoteSession || remotePlayback?.sessionId == sessionId) return
                remotePlayback = RemotePlayback(sessionId, disconnect)
            } else {
                if (remotePlayback?.sessionId != sessionId) return
                remotePlayback = null
            }
            if (keepOnline) service?.publishNotification()
        }
    }

    private var wakeLock: PowerManager.WakeLock? = null
    private var mediaSession: MediaSession? = null
    private var displayedPlayback: RemotePlayback? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        starting = false
        service = this
        val manager = getSystemService(NotificationManager::class.java)
        manager?.createNotificationChannel(
            NotificationChannel(CHANNEL_ID, getString(R.string.connection_channel), NotificationManager.IMPORTANCE_LOW)
        )
        if (!publishNotification()) {
            stopSelf(startId)
            return START_NOT_STICKY
        }
        remotePlayback?.let { playback ->
            if (intent?.action == playback.stopAction) requestDisconnect(playback)
        }
        if (!keepOnline) stopSelf(startId)
        return START_NOT_STICKY
    }

    private fun publishNotification(): Boolean = try {
        updateNotification()
        true
    } catch (error: RuntimeException) {
        releaseMediaSession()
        Log.w("OsmiumConnection", "Unable to update the connection notification", error)
        false
    }

    private fun updateNotification() {
        val openApp = Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP)
        val contentIntent = PendingIntent.getActivity(this, 0, openApp, PendingIntent.FLAG_IMMUTABLE)
        val playback = remotePlayback?.takeIf { keepOnline && remoteSession && !activityVisible }
        val notification = Notification.Builder(this, CHANNEL_ID)
            .setSmallIcon(android.R.drawable.stat_notify_sync)
            .setContentTitle("Osmium")
            .setContentText(getString(if (remoteSession) R.string.connection_active else R.string.connection_online))
            .setContentIntent(contentIntent)
            .setOnlyAlertOnce(true)
            .setOngoing(true)
            .setVisibility(Notification.VISIBILITY_PRIVATE)
        if (playback != null) {
            val session = getOrCreateMediaSession(playback, contentIntent)
            val stopIntent = Intent(this, ConnectionService::class.java).setAction(playback.stopAction)
            val stop = PendingIntent.getService(this, 0, stopIntent, PendingIntent.FLAG_IMMUTABLE)
            notification
                .setStyle(Notification.MediaStyle().setMediaSession(session.sessionToken)
                    .setShowActionsInCompactView(0, 1))
                .addAction(Notification.Action.Builder(
                    Icon.createWithResource(this, DISCONNECT_ICON),
                    getString(R.string.connection_disconnect), stop
                ).build())
                .addAction(Notification.Action.Builder(
                    Icon.createWithResource(this, android.R.drawable.ic_menu_view),
                    getString(R.string.connection_open_app), contentIntent
                ).build())
        } else {
            releaseMediaSession()
        }

        var serviceType = if (Build.VERSION.SDK_INT >= 34) {
            ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE
        } else {
            0
        }
        if (playback != null && Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            serviceType = serviceType or ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK
        }
        ServiceCompat.startForeground(this, NOTIFICATION_ID, notification.build(), serviceType)
        if (keepOnline && remoteSession) {
            if (wakeLock?.isHeld != true) {
                wakeLock = getSystemService(PowerManager::class.java)
                    ?.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "Osmium:RemoteConnection")
                    ?.apply {
                        setReferenceCounted(false)
                        acquire()
                    }
            }
        } else {
            releaseWakeLock()
        }
    }

    private fun getOrCreateMediaSession(playback: RemotePlayback, openApp: PendingIntent): MediaSession {
        val current = mediaSession
        if (current != null && displayedPlayback === playback) return current
        releaseMediaSession()
        val session = MediaSession(this, "OsmiumRemoteSession")
        session.setSessionActivity(openApp)
        session.setMetadata(MediaMetadata.Builder()
            .putString(MediaMetadata.METADATA_KEY_TITLE, getString(R.string.connection_active))
            .putString(MediaMetadata.METADATA_KEY_ARTIST, "Osmium")
            .build())
        session.setCallback(object : MediaSession.Callback() {
            override fun onStop() = requestDisconnect(playback)

            override fun onCustomAction(action: String, extras: Bundle?) {
                if (action == playback.stopAction) requestDisconnect(playback)
            }
        })
        session.setPlaybackState(PlaybackState.Builder()
            .setState(PlaybackState.STATE_PLAYING, PlaybackState.PLAYBACK_POSITION_UNKNOWN, 1f)
            .setActions(PlaybackState.ACTION_STOP)
            .addCustomAction(PlaybackState.CustomAction.Builder(
                playback.stopAction,
                getString(R.string.connection_disconnect),
                DISCONNECT_ICON
            ).build())
            .build())
        session.isActive = true
        displayedPlayback = playback
        mediaSession = session
        return session
    }

    private fun requestDisconnect(playback: RemotePlayback) {
        if (remotePlayback === playback && keepOnline && remoteSession) {
            playback.disconnect(playback.sessionId)
        }
    }

    private fun releaseMediaSession() {
        mediaSession?.release()
        mediaSession = null
        displayedPlayback = null
    }

    private fun releaseWakeLock() {
        wakeLock?.let { if (it.isHeld) it.release() }
        wakeLock = null
    }

    override fun onDestroy() {
        if (service === this) service = null
        releaseMediaSession()
        releaseWakeLock()
        super.onDestroy()
    }
}
