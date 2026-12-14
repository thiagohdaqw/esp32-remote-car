package com.example.carremote

import android.os.Handler
import android.os.Looper
import android.util.Log
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** The app's latest events, kept in memory for the screen and also sent to logcat. */
object AppLog {
    private const val MAX_LINES = 200

    private val lines = ArrayDeque<String>()
    private val time = SimpleDateFormat("HH:mm:ss", Locale.US)
    private val mainThread = Handler(Looper.getMainLooper())

    /** Called on the main thread after a line is added. */
    var onChange: (() -> Unit)? = null

    /** Safe from any thread. */
    fun add(message: String) {
        Log.d("CarRemote", message)
        synchronized(lines) {
            lines.addLast("${time.format(Date())} $message")
            if (lines.size > MAX_LINES) lines.removeFirst()
        }
        mainThread.post { onChange?.invoke() }
    }

    fun text(): String = synchronized(lines) { lines.joinToString("\n") }
}
