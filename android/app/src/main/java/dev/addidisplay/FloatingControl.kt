package dev.addidisplay

import android.app.Activity
import android.content.SharedPreferences
import android.view.Gravity
import android.view.MotionEvent
import android.view.ViewConfiguration
import android.widget.FrameLayout
import kotlin.math.abs
import kotlin.math.roundToInt

internal class FloatingControl(activity: Activity, private val ui: DisplayUi,
                               private val prefs: SharedPreferences, private val container: FrameLayout) {
    companion object {
        val sizes = 28..80
        val opacities = 10..100
    }

    private val wasCompact = prefs.getBoolean("compactSettings", false)
    var sizeDp = prefs.getInt("settingsControlSize", if (wasCompact) 48 else 56).coerceIn(sizes)
        private set
    var opacity = prefs.getInt("settingsOpacity", if (wasCompact) 85 else 65).coerceIn(opacities)
        private set
    private var horizontal = savedPosition("settingsControlX", 1f)
    private var vertical = savedPosition("settingsControlY", 0f)
    private var travelX = 0
    private var travelY = 0
    private val touchSlop = ViewConfiguration.get(activity).scaledTouchSlop
    private var drag: Drag? = null
    private var hovering = false

    private data class Drag(val pointerId: Int, val x: Float, val y: Float,
                            val horizontal: Float, val vertical: Float, var moving: Boolean = false)

    val button = ui.iconButton(R.drawable.ic_monitor, "Open display controls").apply {
        tag = "displaySettingsShortcut"
        tooltipText = "Open display controls. Drag to move."
        layoutParams = FrameLayout.LayoutParams(ui.dp(sizeDp), ui.dp(sizeDp), Gravity.TOP or Gravity.LEFT)
        setOnTouchListener { _, event -> handleTouch(event) }
        setOnFocusChangeListener { _, _ -> updateOpacity() }
        setOnHoverListener { _, event ->
            hovering = event.actionMasked != MotionEvent.ACTION_HOVER_EXIT
            updateOpacity()
            false
        }
    }

    init {
        ui.run { button.themed { styleIcon(this, floating = true); updateOpacity() } }
    }

    private fun savedPosition(key: String, fallback: Float) =
        prefs.getFloat(key, fallback).takeIf(Float::isFinite)?.coerceIn(0f, 1f) ?: fallback

    fun resize(size: Int) {
        sizeDp = size.coerceIn(sizes)
        prefs.edit().putInt("settingsControlSize", sizeDp).apply()
        layout()
    }

    fun setControlOpacity(value: Int) {
        opacity = value.coerceIn(opacities)
        prefs.edit().putInt("settingsOpacity", opacity).apply()
        updateOpacity()
    }

    fun layout() {
        val availableWidth = container.width - container.paddingLeft - container.paddingRight
        val availableHeight = container.height - container.paddingTop - container.paddingBottom
        val size = if (availableWidth > 0 && availableHeight > 0)
            minOf(ui.dp(sizeDp), availableWidth, availableHeight) else ui.dp(sizeDp)
        val horizontalSpace = (availableWidth - size).coerceAtLeast(0)
        val verticalSpace = (availableHeight - size).coerceAtLeast(0)
        val insetX = minOf(ui.dp(16), horizontalSpace / 2)
        val insetY = minOf(ui.dp(16), verticalSpace / 2)
        travelX = horizontalSpace - 2 * insetX
        travelY = verticalSpace - 2 * insetY
        val leftMargin = insetX + (horizontal * travelX).roundToInt()
        val topMargin = insetY + (vertical * travelY).roundToInt()
        val params = button.layoutParams as FrameLayout.LayoutParams
        // SurfaceView composes the overlay using its layout bounds.
        if (params.width != size || params.leftMargin != leftMargin || params.topMargin != topMargin)
            button.layoutParams = params.apply {
                width = size; height = size
                this.leftMargin = leftMargin; this.topMargin = topMargin
            }
        ui.fitFloatingIcon(button, size)
    }

    fun resetPosition() {
        horizontal = 1f
        vertical = 0f
        savePosition()
        layout()
    }

    private fun handleTouch(event: MotionEvent): Boolean {
        if (event.actionMasked == MotionEvent.ACTION_DOWN) {
            drag = Drag(event.getPointerId(0), event.rawX, event.rawY, horizontal, vertical)
            return false
        }
        val touch = drag ?: return true
        when (event.actionMasked) {
            MotionEvent.ACTION_MOVE -> {
                val index = event.findPointerIndex(touch.pointerId)
                if (index < 0) return touch.moving
                val dx = event.getRawX(index) - touch.x
                val dy = event.getRawY(index) - touch.y
                if (!touch.moving && maxOf(abs(dx), abs(dy)) > touchSlop) {
                    touch.moving = true
                    button.parent?.requestDisallowInterceptTouchEvent(true)
                    button.isPressed = false
                    updateOpacity()
                }
                if (touch.moving) {
                    if (travelX > 0) horizontal = (touch.horizontal + dx / travelX).coerceIn(0f, 1f)
                    if (travelY > 0) vertical = (touch.vertical + dy / travelY).coerceIn(0f, 1f)
                    layout()
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL, MotionEvent.ACTION_POINTER_UP -> {
                val cancelled = event.actionMasked == MotionEvent.ACTION_CANCEL
                val pointerUp = event.actionMasked == MotionEvent.ACTION_POINTER_UP
                if (pointerUp && event.getPointerId(event.actionIndex) != touch.pointerId) return touch.moving
                drag = null
                if (touch.moving) {
                    if (cancelled) {
                        horizontal = touch.horizontal
                        vertical = touch.vertical
                        layout()
                    } else savePosition()
                    button.parent?.requestDisallowInterceptTouchEvent(false)
                    updateOpacity()
                }
                if (pointerUp) button.isPressed = false
                return touch.moving || pointerUp
            }
        }
        return touch.moving
    }

    private fun savePosition() {
        prefs.edit().putFloat("settingsControlX", horizontal).putFloat("settingsControlY", vertical).apply()
    }

    private fun updateOpacity() {
        button.alpha = if (button.isFocused || hovering || drag?.moving == true) 1f else opacity / 100f
    }
}
