package app.hackeris.hoa.platform

import android.app.ActivityManager
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.media.MediaMetadata
import android.media.session.MediaSession
import android.media.session.PlaybackState
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.HandlerThread
import android.util.Log
import app.hackeris.hoa.MainActivity
import app.hackeris.hoa.R
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicInteger

/**
 * Android MediaSession + MediaStyle notification backend for @ohos:multimedia.avsession.
 */
object HoaAvSessionManager {
    private const val TAG = "HOA.AVSession"
    private const val CHANNEL_ID = "hoa_avsession_playback"
    private const val NOTIFICATION_ID = 4101

    private const val ACTION_PREFIX = "app.hackeris.hoa.avsession."
    private const val ACTION_PLAY_PAUSE = "${ACTION_PREFIX}PLAY_PAUSE"
    private const val ACTION_PREV = "${ACTION_PREFIX}PREV"
    private const val ACTION_NEXT = "${ACTION_PREFIX}NEXT"
    private const val ACTION_STOP = "${ACTION_PREFIX}STOP"
    private const val ACTION_FAVORITE = "${ACTION_PREFIX}FAVORITE"
    private const val EXTRA_SESSION_ID = "sessionId"

    private const val CUSTOM_ACTION_FAVORITE = "hoa.avsession.favorite"
    private const val CUSTOM_ACTION_LOOP_MODE = "hoa.avsession.loop_mode"

    data class SessionHolder(
        val id: String,
        val tag: String,
        val type: String,
        val mediaSession: MediaSession,
        @Volatile var active: Boolean = false,
        @Volatile var assetId: String = "",
        @Volatile var title: String = "",
        @Volatile var artist: String = "",
        @Volatile var album: String = "",
        @Volatile var durationMs: Long = 0L,
        @Volatile var artwork: Bitmap? = null,
        @Volatile var lastArtworkUri: String = "",
        @Volatile var ohosState: Int = 0,
        @Volatile var positionMs: Long = 0L,
        @Volatile var speed: Float = 1.0f,
        @Volatile var loopMode: Int = 0,
        @Volatile var isFavorite: Boolean = false,
        @Volatile var launchBundle: String = "",
        @Volatile var launchAbility: String = "",
        @Volatile var controlTypes: List<String> = emptyList(),
        @Volatile var released: Boolean = false
    )

    private val seq = AtomicInteger(1)
    private val sessions = ConcurrentHashMap<String, SessionHolder>()

    @Volatile
    private var appContext: Context? = null

    @Volatile
    private var callbackHandler: Handler? = null

    @Volatile
    private var receiverRegistered = false

    private val actionReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context?, intent: Intent?) {
            val action = intent?.action ?: return
            val sid = intent.getStringExtra(EXTRA_SESSION_ID)
            val holder = if (sid != null) sessions[sid] else sessions.values.firstOrNull { it.active }
            if (holder == null || holder.released) return

            when (action) {
                ACTION_PLAY_PAUSE -> {
                    val isPlaying = holder.ohosState == 2
                    emitEvent(holder.id, if (isPlaying) "pause" else "play", null)
                }
                ACTION_PREV -> emitEvent(holder.id, "playPrevious", null)
                ACTION_NEXT -> emitEvent(holder.id, "playNext", null)
                ACTION_STOP -> emitEvent(holder.id, "stop", null)
                ACTION_FAVORITE -> emitEvent(holder.id, "toggleFavorite", holder.assetId)
            }
        }
    }

    fun init(context: Context) {
        val ctx = context.applicationContext ?: context
        appContext = ctx
        ensureHandler()
        ensureChannel(ctx)
        ensureReceiver(ctx)
    }

    @Synchronized
    private fun ensureHandler(): Handler {
        callbackHandler?.let { return it }
        val thread = HandlerThread("HOA-AVSession").apply {
            isDaemon = true
            start()
        }
        return Handler(thread.looper).also { callbackHandler = it }
    }

    private fun ensureChannel(ctx: Context) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val nm = ctx.getSystemService(NotificationManager::class.java) ?: return
            if (nm.getNotificationChannel(CHANNEL_ID) == null) {
                val ch = NotificationChannel(
                    CHANNEL_ID,
                    "Media Playback",
                    NotificationManager.IMPORTANCE_LOW
                ).apply {
                    description = "Media playback controls for running HarmonyOS apps"
                    setShowBadge(false)
                }
                nm.createNotificationChannel(ch)
            }
        }
    }

    @Synchronized
    private fun ensureReceiver(ctx: Context) {
        if (receiverRegistered) return
        val filter = IntentFilter().apply {
            addAction(ACTION_PLAY_PAUSE)
            addAction(ACTION_PREV)
            addAction(ACTION_NEXT)
            addAction(ACTION_STOP)
            addAction(ACTION_FAVORITE)
        }
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                ctx.registerReceiver(actionReceiver, filter, Context.RECEIVER_NOT_EXPORTED)
            } else {
                @Suppress("DEPRECATION")
                ctx.registerReceiver(actionReceiver, filter)
            }
            receiverRegistered = true
        } catch (e: Throwable) {
            Log.w(TAG, "Failed to register media action receiver: ${e.message}")
        }
    }

    fun handle(method: String, args: JSONArray): Any? {
        return when (method) {
            "create" -> {
                val tag = args.optString(0, "default")
                val type = args.optString(1, "audio")
                createSession(tag, type)
            }
            "activate" -> {
                val sid = args.optString(0)
                setActive(sid, true)
                null
            }
            "deactivate" -> {
                val sid = args.optString(0)
                setActive(sid, false)
                null
            }
            "destroy" -> {
                val sid = args.optString(0)
                destroySession(sid)
                null
            }
            "setAVMetadata" -> {
                val sid = args.optString(0)
                val meta = args.optJSONObject(1) ?: JSONObject()
                setAVMetadata(sid, meta)
                null
            }
            "setAVPlaybackState" -> {
                val sid = args.optString(0)
                val st = args.optJSONObject(1) ?: JSONObject()
                setAVPlaybackState(sid, st)
                null
            }
            "setLaunchAbility" -> {
                val sid = args.optString(0)
                val info = args.optJSONObject(1) ?: JSONObject()
                setLaunchAbility(sid, info)
                null
            }
            "setMediaCenterControlType" -> {
                val sid = args.optString(0)
                val controls = args.optJSONArray(1) ?: JSONArray()
                setControlTypes(sid, controls)
                null
            }
            else -> throw HoaPlatformException(401, "Unsupported avsession method: $method")
        }
    }

    private fun createSession(tag: String, type: String): String {
        val ctx = appContext ?: throw HoaPlatformException(-1, "Application context unavailable")
        val handler = ensureHandler()
        val id = "hoa_avs_${seq.getAndIncrement()}"
        val mediaSession = MediaSession(ctx, "HOA-$tag-$id")
        @Suppress("DEPRECATION")
        mediaSession.setFlags(
            MediaSession.FLAG_HANDLES_MEDIA_BUTTONS or MediaSession.FLAG_HANDLES_TRANSPORT_CONTROLS
        )
        val holder = SessionHolder(id = id, tag = tag, type = type, mediaSession = mediaSession)
        mediaSession.setCallback(object : MediaSession.Callback() {
            override fun onPlay() = emitEvent(id, "play", null)
            override fun onPause() = emitEvent(id, "pause", null)
            override fun onStop() = emitEvent(id, "stop", null)
            override fun onSkipToNext() = emitEvent(id, "playNext", null)
            override fun onSkipToPrevious() = emitEvent(id, "playPrevious", null)
            override fun onSeekTo(pos: Long) = emitEvent(id, "seek", pos)
            override fun onSetPlaybackSpeed(speed: Float) = emitEvent(id, "setSpeed", speed.toDouble())
            override fun onFastForward() = emitEvent(id, "fastForward", null)
            override fun onRewind() = emitEvent(id, "rewind", null)
            override fun onCustomAction(action: String, extras: Bundle?) {
                when (action) {
                    CUSTOM_ACTION_FAVORITE -> emitEvent(id, "toggleFavorite", holder.assetId)
                    CUSTOM_ACTION_LOOP_MODE -> {
                        val next = (holder.loopMode + 1) % 4
                        emitEvent(id, "setLoopMode", next)
                    }
                }
            }
        }, handler)
        sessions[id] = holder
        updatePlaybackStateInternal(holder)
        Log.i(TAG, "createSession id=$id tag=$tag type=$type")
        return id
    }

    private fun requireSession(sid: String): SessionHolder {
        return sessions[sid]?.takeIf { !it.released }
            ?: throw HoaPlatformException(6600101, "Session does not exist: $sid")
    }

    private fun setActive(sid: String, active: Boolean) {
        val holder = requireSession(sid)
        holder.active = active
        holder.mediaSession.isActive = active
        if (active) {
            updateNotification(holder)
        } else {
            cancelNotificationIfNoActive()
        }
    }

    private fun destroySession(sid: String) {
        val holder = sessions.remove(sid) ?: return
        holder.released = true
        holder.active = false
        try {
            holder.mediaSession.isActive = false
            holder.mediaSession.release()
        } catch (e: Throwable) {
            Log.w(TAG, "release failed: ${e.message}")
        }
        cancelNotificationIfNoActive()
    }

    private fun setAVMetadata(sid: String, meta: JSONObject) {
        val holder = requireSession(sid)
        if (meta.has("assetId")) holder.assetId = meta.optString("assetId", holder.assetId)
        if (meta.has("title")) holder.title = meta.optString("title", holder.title)
        if (meta.has("artist")) holder.artist = meta.optString("artist", holder.artist)
        if (meta.has("album")) holder.album = meta.optString("album", holder.album)
        if (meta.has("duration")) {
            val d = meta.optLong("duration", -1L)
            if (d >= 0L) holder.durationMs = d
        }
        val imageUri = meta.optString("mediaImage", "")
        if (imageUri.isNotBlank() && imageUri != holder.lastArtworkUri) {
            holder.lastArtworkUri = imageUri
            loadArtworkAsync(holder, imageUri)
        }
        pushMetadata(holder)
        if (holder.active) {
            updateNotification(holder)
        }
    }

    private fun pushMetadata(holder: SessionHolder) {
        if (holder.released) return
        val b = MediaMetadata.Builder()
            .putString(MediaMetadata.METADATA_KEY_MEDIA_ID, holder.assetId)
            .putString(MediaMetadata.METADATA_KEY_TITLE, holder.title)
            .putString(MediaMetadata.METADATA_KEY_DISPLAY_TITLE, holder.title)
            .putString(MediaMetadata.METADATA_KEY_ARTIST, holder.artist)
            .putString(MediaMetadata.METADATA_KEY_DISPLAY_SUBTITLE, holder.artist)
            .putString(MediaMetadata.METADATA_KEY_ALBUM, holder.album)
        if (holder.durationMs > 0L) {
            b.putLong(MediaMetadata.METADATA_KEY_DURATION, holder.durationMs)
        }
        holder.artwork?.let { bmp ->
            b.putBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART, bmp)
            b.putBitmap(MediaMetadata.METADATA_KEY_DISPLAY_ICON, bmp)
        }
        holder.mediaSession.setMetadata(b.build())
    }

    private fun setAVPlaybackState(sid: String, st: JSONObject) {
        val holder = requireSession(sid)
        if (st.has("state")) holder.ohosState = st.optInt("state", holder.ohosState)
        st.optJSONObject("position")?.let { pos ->
            holder.positionMs = pos.optLong("elapsedTime", holder.positionMs).coerceAtLeast(0L)
        }
        if (st.has("speed")) {
            val s = st.optDouble("speed", holder.speed.toDouble()).toFloat()
            if (s > 0f) holder.speed = s
        }
        if (st.has("duration")) {
            val d = st.optLong("duration", -1L)
            if (d > 0L && d != holder.durationMs) {
                holder.durationMs = d
                pushMetadata(holder)
            }
        }
        if (st.has("loopMode")) holder.loopMode = st.optInt("loopMode", holder.loopMode)
        if (st.has("isFavorite")) holder.isFavorite = st.optBoolean("isFavorite", holder.isFavorite)

        updatePlaybackStateInternal(holder)
        if (holder.active) {
            updateNotification(holder)
        }
    }

    internal fun mapOhosStateToAndroid(ohosState: Int): Int {
        return when (ohosState) {
            0 -> PlaybackState.STATE_NONE
            1 -> PlaybackState.STATE_CONNECTING
            2 -> PlaybackState.STATE_PLAYING
            3 -> PlaybackState.STATE_PAUSED
            4, 5 -> PlaybackState.STATE_STOPPED
            6 -> PlaybackState.STATE_BUFFERING
            7 -> PlaybackState.STATE_FAST_FORWARDING
            8 -> PlaybackState.STATE_ERROR
            9 -> PlaybackState.STATE_REWINDING
            10 -> PlaybackState.STATE_NONE
            else -> PlaybackState.STATE_NONE
        }
    }

    private fun updatePlaybackStateInternal(holder: SessionHolder) {
        if (holder.released) return
        val actions = PlaybackState.ACTION_PLAY or
            PlaybackState.ACTION_PAUSE or
            PlaybackState.ACTION_PLAY_PAUSE or
            PlaybackState.ACTION_STOP or
            PlaybackState.ACTION_SKIP_TO_NEXT or
            PlaybackState.ACTION_SKIP_TO_PREVIOUS or
            PlaybackState.ACTION_SEEK_TO or
            PlaybackState.ACTION_SET_PLAYBACK_SPEED or
            PlaybackState.ACTION_FAST_FORWARD or
            PlaybackState.ACTION_REWIND

        val androidState = mapOhosStateToAndroid(holder.ohosState)
        val effectiveSpeed = if (androidState == PlaybackState.STATE_PLAYING) holder.speed else 0f
        val pb = PlaybackState.Builder()
            .setActions(actions)
            .setState(androidState, holder.positionMs, effectiveSpeed)
            .addCustomAction(
                CUSTOM_ACTION_FAVORITE,
                if (holder.isFavorite) "Unfavorite" else "Favorite",
                if (holder.isFavorite) android.R.drawable.btn_star_big_on else android.R.drawable.btn_star_big_off
            )
            .addCustomAction(
                CUSTOM_ACTION_LOOP_MODE,
                "Loop Mode",
                android.R.drawable.ic_menu_rotate
            )
            .build()
        holder.mediaSession.setPlaybackState(pb)
    }

    private fun setLaunchAbility(sid: String, info: JSONObject) {
        val holder = requireSession(sid)
        holder.launchBundle = info.optString("bundleName", holder.launchBundle)
        holder.launchAbility = info.optString("abilityName", holder.launchAbility)
        val intent = buildLaunchPendingIntent()
        if (intent != null) {
            holder.mediaSession.setSessionActivity(intent)
        }
    }

    private fun setControlTypes(sid: String, arr: JSONArray) {
        val holder = requireSession(sid)
        val list = ArrayList<String>(arr.length())
        for (i in 0 until arr.length()) {
            val item = arr.optString(i, "")
            if (item.isNotEmpty()) list.add(item)
        }
        holder.controlTypes = list
    }

    private fun buildLaunchPendingIntent(): PendingIntent? {
        val ctx = appContext ?: return null
        val launchIntent = findActiveAbilityIntent(ctx) ?: Intent(ctx, MainActivity::class.java).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP)
        }
        return PendingIntent.getActivity(
            ctx,
            100,
            launchIntent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
    }

    private fun findActiveAbilityIntent(ctx: Context): Intent? {
        return try {
            val am = ctx.getSystemService(Context.ACTIVITY_SERVICE) as? ActivityManager
            val topActivity = am?.appTasks?.firstOrNull()?.taskInfo?.baseActivity
            if (topActivity != null) {
                Intent().apply {
                    component = topActivity
                    addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_REORDER_TO_FRONT)
                }
            } else {
                null
            }
        } catch (_: Throwable) {
            null
        }
    }

    private fun actionPendingIntent(ctx: Context, action: String, reqCode: Int, sid: String): PendingIntent {
        val intent = Intent(action).apply {
            setPackage(ctx.packageName)
            putExtra(EXTRA_SESSION_ID, sid)
        }
        return PendingIntent.getBroadcast(
            ctx,
            reqCode,
            intent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
    }

    private fun updateNotification(holder: SessionHolder) {
        val ctx = appContext ?: return
        if (holder.released || !holder.active) return
        val nm = ctx.getSystemService(NotificationManager::class.java) ?: return

        val isPlaying = holder.ohosState == 2
        val prevPi = actionPendingIntent(ctx, ACTION_PREV, 201, holder.id)
        val playPausePi = actionPendingIntent(ctx, ACTION_PLAY_PAUSE, 202, holder.id)
        val nextPi = actionPendingIntent(ctx, ACTION_NEXT, 203, holder.id)
        val favPi = actionPendingIntent(ctx, ACTION_FAVORITE, 204, holder.id)

        val builder = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            Notification.Builder(ctx, CHANNEL_ID)
        } else {
            @Suppress("DEPRECATION")
            Notification.Builder(ctx)
        }

        val title = holder.title.ifBlank { holder.tag.ifBlank { "HOA Media" } }
        val subtitle = listOf(holder.artist, holder.album).filter { it.isNotBlank() }.joinToString(" - ")
        builder
            .setSmallIcon(R.mipmap.ic_launcher)
            .setContentTitle(title)
            .setContentText(subtitle.ifBlank { "Playing audio" })
            .setOngoing(isPlaying)
            .setOnlyAlertOnce(true)
            .setVisibility(Notification.VISIBILITY_PUBLIC)
            .setStyle(
                Notification.MediaStyle()
                    .setMediaSession(holder.mediaSession.sessionToken)
                    .setShowActionsInCompactView(0, 1, 2)
            )
            .addAction(
                Notification.Action.Builder(
                    android.graphics.drawable.Icon.createWithResource(ctx, android.R.drawable.ic_media_previous),
                    "Previous",
                    prevPi
                ).build()
            )
            .addAction(
                Notification.Action.Builder(
                    android.graphics.drawable.Icon.createWithResource(
                        ctx,
                        if (isPlaying) android.R.drawable.ic_media_pause else android.R.drawable.ic_media_play
                    ),
                    if (isPlaying) "Pause" else "Play",
                    playPausePi
                ).build()
            )
            .addAction(
                Notification.Action.Builder(
                    android.graphics.drawable.Icon.createWithResource(ctx, android.R.drawable.ic_media_next),
                    "Next",
                    nextPi
                ).build()
            )
            .addAction(
                Notification.Action.Builder(
                    android.graphics.drawable.Icon.createWithResource(
                        ctx,
                        if (holder.isFavorite) android.R.drawable.btn_star_big_on else android.R.drawable.btn_star_big_off
                    ),
                    "Favorite",
                    favPi
                ).build()
            )

        holder.artwork?.let { builder.setLargeIcon(it) }
        buildLaunchPendingIntent()?.let { builder.setContentIntent(it) }

        try {
            nm.notify(NOTIFICATION_ID, builder.build())
        } catch (e: SecurityException) {
            Log.w(TAG, "Notification permission missing: ${e.message}")
        }
    }

    private fun cancelNotificationIfNoActive() {
        val ctx = appContext ?: return
        if (sessions.values.any { it.active && !it.released }) return
        try {
            ctx.getSystemService(NotificationManager::class.java)?.cancel(NOTIFICATION_ID)
        } catch (_: Throwable) {
        }
    }

    private fun loadArtworkAsync(holder: SessionHolder, uriStr: String) {
        Thread({
            val bmp = decodeArtwork(uriStr) ?: return@Thread
            if (holder.released || holder.lastArtworkUri != uriStr) {
                bmp.recycle()
                return@Thread
            }
            holder.artwork = bmp
            pushMetadata(holder)
            if (holder.active) {
                updateNotification(holder)
            }
        }, "hoa-avsession-art").apply {
            isDaemon = true
            start()
        }
    }

    private fun decodeArtwork(uriStr: String): Bitmap? {
        return try {
            val rawBytes: ByteArray? = when {
                uriStr.startsWith("http://") || uriStr.startsWith("https://") -> {
                    val conn = (URL(uriStr).openConnection() as HttpURLConnection).apply {
                        connectTimeout = 4000
                        readTimeout = 4000
                    }
                    try {
                        if (conn.responseCode in 200..299) conn.inputStream.use { it.readBytes() } else null
                    } finally {
                        conn.disconnect()
                    }
                }
                uriStr.startsWith("content://") -> {
                    appContext?.contentResolver?.openInputStream(Uri.parse(uriStr))?.use { it.readBytes() }
                }
                uriStr.startsWith("file://") -> {
                    val path = Uri.parse(uriStr).path
                    if (path != null) File(path).takeIf { it.isFile }?.readBytes() else null
                }
                else -> File(uriStr).takeIf { it.isFile }?.readBytes()
            }
            if (rawBytes == null || rawBytes.isEmpty()) return null
            val opts = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            BitmapFactory.decodeByteArray(rawBytes, 0, rawBytes.size, opts)
            var sample = 1
            val maxDim = maxOf(opts.outWidth, opts.outHeight)
            while (maxDim / sample > 512) sample *= 2
            val decOpts = BitmapFactory.Options().apply { inSampleSize = sample }
            BitmapFactory.decodeByteArray(rawBytes, 0, rawBytes.size, decOpts)
        } catch (e: Throwable) {
            Log.d(TAG, "Artwork decode skipped for $uriStr: ${e.message}")
            null
        }
    }

    private fun emitEvent(sessionId: String, event: String, arg: Any?) {
        val payload = JSONObject().apply {
            put("sessionId", sessionId)
            put("arg", arg ?: JSONObject.NULL)
        }
        HoaPlatformBridge.emit("multimedia.avsession", event, payload)
    }
}
