package com.example.carremote

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothSocket
import java.io.IOException
import java.util.UUID
import kotlin.concurrent.thread

/**
 * Serial (SPP) link to a paired car. It repeats the current command every few milliseconds,
 * as the car stops when it hears nothing for half a second.
 */
@SuppressLint("MissingPermission") // the activity asks before creating one
class CarConnection(
    private val device: BluetoothDevice,
    private val onConnected: () -> Unit,
    private val onClosed: (wasConnected: Boolean) -> Unit,
) {
    /** -100..100, positive is forward and right. */
    @Volatile var drive = 0
    @Volatile var steer = 0

    @Volatile private var closed = false
    @Volatile private var socket: BluetoothSocket? = null

    /** Both callbacks run on the connection thread, and neither runs after [close]. */
    fun start() {
        thread(name = "car") {
            var connected = false
            try {
                val link = connect()
                connected = true
                if (!closed) onConnected()
                var last = ""
                while (!closed) {
                    val command = "$drive,$steer"
                    link.outputStream.write("$command\n".toByteArray())
                    // The same command repeats, so only what differs is logged
                    if (command != last) {
                        last = command
                        AppLog.add("Sent $command")
                    }
                    Thread.sleep(SEND_EVERY_MS)
                }
            } catch (e: IOException) {
                if (!closed) AppLog.add("Link error: ${e.message}")
            } finally {
                closeSocket()
                if (!closed) onClosed(connected)
            }
        }
    }

    fun close() {
        closed = true
        closeSocket() // also interrupts a connect() in progress
    }

    /** The car may be busy searching for its controller, so try a few times. */
    private fun connect(): BluetoothSocket {
        var attempt = 1
        while (true) {
            val link = device.createRfcommSocketToServiceRecord(SERIAL_PORT)
            socket = link
            try {
                if (closed) throw IOException("closed")
                link.connect()
                return link
            } catch (e: IOException) {
                closeSocket()
                AppLog.add("Attempt $attempt failed: ${e.message}")
                if (closed || attempt++ == ATTEMPTS) throw e
                Thread.sleep(1000)
            }
        }
    }

    private fun closeSocket() {
        try {
            socket?.close()
        } catch (_: IOException) {
            // Nothing to do
        }
    }

    private companion object {
        val SERIAL_PORT: UUID = UUID.fromString("00001101-0000-1000-8000-00805F9B34FB")
        const val SEND_EVERY_MS = 50L
        const val ATTEMPTS = 3
    }
}
