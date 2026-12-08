package com.osmium.osmium_mobile

import android.os.Build
import android.util.Log
import android.view.Surface
import android.view.SurfaceHolder
import android.view.Window
import kotlin.math.abs
import kotlin.math.roundToInt

internal class SessionRefreshRate(private val window: Window) : SurfaceHolder.Callback {
    private var frameRate = 0f
    private var surfaceHolder: SurfaceHolder? = null
    private var surface: Surface? = null

    fun attachSurface(holder: SurfaceHolder?) {
        if (surfaceHolder === holder) return
        if (frameRate > 0f) applySurfaceFrameRate(0f)
        surfaceHolder?.removeCallback(this)
        surfaceHolder = holder
        surface = holder?.surface?.takeIf { it.isValid }
        holder?.addCallback(this)
        if (frameRate > 0f) applyFrameRate()
    }

    fun setFrameRate(fps: Float) {
        if (frameRate == fps) return
        frameRate = fps
        applyFrameRate()
    }

    override fun surfaceCreated(holder: SurfaceHolder) {
        surface = holder.surface
        if (frameRate > 0f) applyFrameRate()
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) = Unit

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        if (frameRate > 0f) applySurfaceFrameRate(0f)
        surface = null
        if (frameRate > 0f) applyWindowFrameRate(0f)
    }

    private fun applyFrameRate() {
        val fps = if (surfaceHolder == null || surface?.isValid == true) frameRate else 0f
        applyWindowFrameRate(fps)
        applySurfaceFrameRate(fps)
    }

    private fun applySurfaceFrameRate(fps: Float) {
        val target = surface ?: return
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R || !target.isValid) return
        try {
            target.setFrameRate(fps, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE)
        } catch (e: RuntimeException) {
            Log.w("SessionRefreshRate", "Could not set surface frame rate to $fps", e)
        }
    }

    private fun applyWindowFrameRate(fps: Float) {
        val preferredRate = if (fps == 0f ||
            Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE
        ) {
            fps
        } else {
            supportedWindowFrameRate(fps)
        }
        val attributes = window.attributes
        if (attributes.preferredRefreshRate != preferredRate) {
            attributes.preferredRefreshRate = preferredRate
            window.attributes = attributes
        }
    }

    private fun supportedWindowFrameRate(fps: Float): Float {
        val supportedRates = window.decorView.display?.supportedRefreshRates ?: return 0f
        val compatibleRate = supportedRates.filter { rate ->
            val multiple = (rate / fps).roundToInt()
            multiple > 0 && abs(rate - multiple * fps) < 0.5f
        }.minOrNull()
        return compatibleRate ?: supportedRates.minByOrNull { abs(it - fps) } ?: 0f
    }
}
