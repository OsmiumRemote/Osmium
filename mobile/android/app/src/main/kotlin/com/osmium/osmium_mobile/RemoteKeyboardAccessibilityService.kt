package com.osmium.osmium_mobile

import android.accessibilityservice.AccessibilityService
import android.accessibilityservice.AccessibilityServiceInfo
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.hardware.input.InputManager
import android.os.Handler
import android.view.InputDevice
import android.view.KeyEvent
import android.view.accessibility.AccessibilityEvent
import android.view.accessibility.AccessibilityManager

class RemoteKeyboardAccessibilityService : AccessibilityService(), InputManager.InputDeviceListener {
    private data class Key(val deviceId: Int, val scanCode: Int, val keyCode: Int)
    private class Press(var target: InputCaptureBridge?)

    private val pressed = mutableMapOf<Key, Press>()
    private var inputManager: InputManager? = null
    private var filterRequested: Boolean? = null

    override fun onServiceConnected() {
        super.onServiceConnected()
        instance = this
        inputManager = getSystemService(InputManager::class.java)?.also {
            it.registerInputDeviceListener(this, Handler(mainLooper))
        }
        updateFilter()
    }

    override fun onAccessibilityEvent(event: AccessibilityEvent?) = Unit

    override fun onInterrupt() {
        releasePressedKeys()
    }

    override fun onKeyEvent(event: KeyEvent): Boolean {
        val key = Key(event.deviceId, event.scanCode, event.keyCode)
        val press = pressed[key]
        if (event.action == KeyEvent.ACTION_UP) {
            if (press == null) return false
            pressed.remove(key)
            releaseKey(key, press)
            updateFilter()
            return true
        }
        if (event.action != KeyEvent.ACTION_DOWN) return false
        if (press != null && event.repeatCount > 0) {
            press.target?.emitPhysicalKey(key.deviceId, key.scanCode, key.keyCode, true)
            return true
        }
        if (press != null) {
            pressed.remove(key)
            releaseKey(key, press)
            updateFilter()
        }

        val target = activeTarget ?: return false
        if (event.repeatCount != 0 || !event.isFromSource(InputDevice.SOURCE_KEYBOARD) ||
            event.isFromSource(InputDevice.SOURCE_GAMEPAD) || event.isFromSource(InputDevice.SOURCE_JOYSTICK) ||
            event.device?.isVirtual != false || (event.flags and KeyEvent.FLAG_SOFT_KEYBOARD) != 0 ||
            !target.canCapturePhysicalKey(key.scanCode, key.keyCode)) {
            return false
        }
        if (!target.emitPhysicalKey(key.deviceId, key.scanCode, key.keyCode, true)) return false
        pressed[key] = Press(target)
        return true
    }

    override fun onInputDeviceAdded(deviceId: Int) = Unit

    override fun onInputDeviceChanged(deviceId: Int) = Unit

    override fun onInputDeviceRemoved(deviceId: Int) {
        val entries = pressed.iterator()
        while (entries.hasNext()) {
            val (key, press) = entries.next()
            if (key.deviceId == deviceId) {
                releaseKey(key, press)
                entries.remove()
            }
        }
        updateFilter()
    }

    override fun onUnbind(intent: Intent?): Boolean {
        disconnect()
        return super.onUnbind(intent)
    }

    override fun onDestroy() {
        disconnect()
        super.onDestroy()
    }

    private fun releaseKey(key: Key, press: Press) {
        press.target?.emitPhysicalKey(key.deviceId, key.scanCode, key.keyCode, false)
        press.target = null
    }

    private fun releasePressedKeys() {
        pressed.forEach { (key, press) -> releaseKey(key, press) }
    }

    private fun updateFilter() {
        val filtering = activeTarget != null || pressed.isNotEmpty()
        if (filtering == filterRequested) return
        val info = serviceInfo ?: return
        val flag = AccessibilityServiceInfo.FLAG_REQUEST_FILTER_KEY_EVENTS
        val flags = if (filtering) info.flags or flag else info.flags and flag.inv()
        if (flags != info.flags) {
            info.flags = flags
            serviceInfo = info
        }
        filterRequested = filtering
    }

    private fun disconnect() {
        if (instance === this) instance = null
        inputManager?.unregisterInputDeviceListener(this)
        inputManager = null
        filterRequested = null
        releasePressedKeys()
        pressed.clear()
    }

    companion object {
        private var instance: RemoteKeyboardAccessibilityService? = null
        private var activeTarget: InputCaptureBridge? = null

        fun setCaptureTarget(bridge: InputCaptureBridge, enabled: Boolean) {
            if (!enabled && activeTarget !== bridge) return
            val next = if (enabled) bridge else null
            if (activeTarget === next) return
            instance?.releasePressedKeys()
            activeTarget = next
            instance?.updateFilter()
        }

        fun isEnabled(context: Context): Boolean {
            val manager = context.getSystemService(AccessibilityManager::class.java) ?: return false
            val target = ComponentName(context, RemoteKeyboardAccessibilityService::class.java)
            return manager.getEnabledAccessibilityServiceList(AccessibilityServiceInfo.FEEDBACK_ALL_MASK).any {
                val service = it.resolveInfo.serviceInfo
                ComponentName(service.packageName, service.name) == target
            }
        }
    }
}
