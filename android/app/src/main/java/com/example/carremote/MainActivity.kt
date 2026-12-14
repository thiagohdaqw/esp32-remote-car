package com.example.carremote

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.view.View
import android.widget.Button
import android.widget.TextView

/** Finds the car, pairs with it, connects and drives it with two sliders. */
@SuppressLint("MissingPermission") // every path goes through hasPermissions() first
class MainActivity : Activity() {

    private val adapter: BluetoothAdapter? by lazy {
        getSystemService(BluetoothManager::class.java).adapter
    }
    private lateinit var status: TextView
    private lateinit var connectButton: Button
    private lateinit var drive: SliderView
    private lateinit var steer: SliderView

    private var connection: CarConnection? = null
    private var car: BluetoothDevice? = null // being searched for or paired
    private var searching = false
    private var visible = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)
        status = findViewById(R.id.status)
        connectButton = findViewById(R.id.connect)
        drive = findViewById(R.id.drive)
        steer = findViewById(R.id.steer)
        drive.onChange = ::sendControls
        steer.onChange = ::sendControls

        val log = findViewById<View>(R.id.log)
        findViewById<Button>(R.id.logs).setOnClickListener {
            log.visibility = if (log.visibility == View.VISIBLE) View.INVISIBLE else View.VISIBLE
        }

        connectButton.setOnClickListener {
            if (connection != null || searching) disconnect(R.string.not_connected) else findCar()
        }

        val filter = IntentFilter().apply {
            addAction(BluetoothDevice.ACTION_FOUND)
            addAction(BluetoothDevice.ACTION_NAME_CHANGED)
            addAction(BluetoothDevice.ACTION_BOND_STATE_CHANGED)
            addAction(BluetoothAdapter.ACTION_DISCOVERY_FINISHED)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            registerReceiver(receiver, filter, RECEIVER_EXPORTED) // sent by the Bluetooth app
        } else {
            registerReceiver(receiver, filter)
        }
    }

    private fun showStatus(message: Int) {
        status.setText(message)
        AppLog.add(getString(message))
    }

    override fun onStart() {
        super.onStart()
        visible = true
    }

    /** Leaving the app must never leave the car moving. */
    override fun onStop() {
        visible = false
        if (connection != null || searching) disconnect(R.string.not_connected)
        super.onStop()
    }

    override fun onDestroy() {
        unregisterReceiver(receiver)
        super.onDestroy()
    }

    private val permissions: Array<String> =
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
        } else {
            arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)
        }

    private fun hasPermissions() =
        permissions.all { checkSelfPermission(it) == PackageManager.PERMISSION_GRANTED }

    override fun onRequestPermissionsResult(code: Int, asked: Array<String>, results: IntArray) {
        super.onRequestPermissionsResult(code, asked, results)
        if (hasPermissions()) findCar() else showStatus(R.string.permission_needed)
    }

    /** Uses the car already paired, otherwise searches for it. */
    private fun findCar() {
        val bluetooth = adapter ?: return
        if (!hasPermissions()) {
            requestPermissions(permissions, 0)
            return
        }
        if (!bluetooth.isEnabled) {
            showStatus(R.string.bluetooth_off)
            startActivity(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE))
            return
        }
        val paired = bluetooth.bondedDevices.firstOrNull { it.name == getString(R.string.car_name) }
        if (paired != null) {
            connect(paired)
            return
        }
        car = null
        bluetooth.cancelDiscovery()
        searching = bluetooth.startDiscovery()
        showStatus(if (searching) R.string.searching else R.string.search_failed)
        if (searching) connectButton.setText(R.string.disconnect)
    }

    private val receiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            if (intent.action == BluetoothAdapter.ACTION_DISCOVERY_FINISHED) {
                if (searching && car == null) disconnect(R.string.not_found)
                return
            }
            val device = deviceFrom(intent) ?: return
            if (intent.action == BluetoothDevice.ACTION_BOND_STATE_CHANGED) {
                onBondChanged(device, intent.getIntExtra(BluetoothDevice.EXTRA_BOND_STATE, 0))
            } else if (searching && car == null && device.name == getString(R.string.car_name)) {
                car = device
                adapter?.cancelDiscovery() // searching slows down pairing
                showStatus(R.string.pairing)
                if (!device.createBond()) disconnect(R.string.pairing_failed)
            }
        }
    }

    private fun onBondChanged(device: BluetoothDevice, state: Int) {
        if (device != car) return
        when (state) {
            BluetoothDevice.BOND_BONDED -> {
                car = null
                searching = false
                if (visible) connect(device) else showStatus(R.string.paired)
            }
            BluetoothDevice.BOND_NONE -> disconnect(R.string.pairing_failed)
        }
    }

    @Suppress("DEPRECATION")
    private fun deviceFrom(intent: Intent): BluetoothDevice? =
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            intent.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE, BluetoothDevice::class.java)
        } else {
            intent.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE)
        }

    private fun connect(device: BluetoothDevice) {
        searching = false
        adapter?.cancelDiscovery()
        showStatus(R.string.connecting)
        connectButton.setText(R.string.disconnect)

        lateinit var link: CarConnection
        link = CarConnection(
            device,
            onConnected = {
                runOnUiThread { if (connection === link) showStatus(R.string.connected) }
            },
            onClosed = { wasConnected ->
                runOnUiThread {
                    if (connection === link) {
                        disconnect(
                            if (wasConnected) R.string.connection_lost else R.string.connection_failed
                        )
                    }
                }
            },
        )
        connection = link
        sendControls()
        link.start()
    }

    private fun disconnect(message: Int) {
        searching = false
        car = null
        if (hasPermissions()) adapter?.cancelDiscovery()
        connection?.close()
        connection = null
        showStatus(message)
        connectButton.setText(R.string.connect)
    }

    private fun sendControls() {
        val link = connection ?: return
        link.drive = drive.value
        link.steer = steer.value
    }
}
