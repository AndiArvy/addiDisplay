package dev.addidisplay

import android.app.Activity
import android.app.Dialog
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.graphics.drawable.StateListDrawable
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.Window
import android.view.WindowInsets
import android.view.WindowManager
import android.widget.*

internal class DisplayUi(private val activity: Activity, initialPalette: AppPalette) {
    enum class Action { SECONDARY, PRIMARY, QUIET, DANGER }

    var palette = initialPalette
        private set
    private val themeUpdates = mutableListOf<() -> Unit>()
    private val medium = Typeface.create("sans-serif-medium", Typeface.NORMAL)
    private val semibold = Typeface.create(Typeface.DEFAULT, 600, false)

    fun applyPalette(newPalette: AppPalette) {
        if (palette == newPalette) return
        palette = newPalette
        themeUpdates.forEach { it() }
    }

    fun <T : View> T.themed(update: T.() -> Unit): T {
        update()
        themeUpdates.add { update() }
        return this
    }

    fun dp(value: Int) = (value * activity.resources.displayMetrics.density + 0.5f).toInt()

    fun shape(color: Int, radius: Int, border: Int = Color.TRANSPARENT) = GradientDrawable().apply {
        setColor(color)
        cornerRadius = dp(radius).toFloat()
        if (border != Color.TRANSPARENT) setStroke(dp(1), border)
    }

    fun ripple(surface: Int, content: Int, radius: Int = 12,
               border: Int = Color.TRANSPARENT, selected: Int? = null, disabled: Int? = null): RippleDrawable {
        val states = StateListDrawable().apply {
            fun layer(color: Int, line: Int) = shape(color, radius, line)
            if (disabled != null) addState(intArrayOf(-android.R.attr.state_enabled), layer(disabled, palette.line))
            if (selected != null) {
                addState(intArrayOf(android.R.attr.state_checked, android.R.attr.state_focused), layer(selected, palette.ink))
                addState(intArrayOf(android.R.attr.state_checked), layer(selected, palette.accent))
            }
            val focus = if (surface == palette.accent) content else palette.accent
            addState(intArrayOf(android.R.attr.state_focused), layer(surface, focus))
            addState(intArrayOf(android.R.attr.state_hovered), layer(if (surface == Color.TRANSPARENT) palette.control else surface, palette.line))
            addState(intArrayOf(), layer(surface, border))
        }
        return RippleDrawable(ColorStateList.valueOf((content and 0xffffff) or 0x26000000), states, shape(Color.WHITE, radius))
    }

    fun text(value: String, size: Float, secondary: Boolean = false, bold: Boolean = false) =
        TextView(activity).apply {
            text = value
            textSize = size
            if (bold) typeface = semibold
            setLineSpacing(dp(2).toFloat(), 1f)
        }.themed { setTextColor(if (secondary) palette.muted else palette.ink) }

    fun heading(value: String, size: Float = 18f) = text(value, size, bold = true).apply {
        isAccessibilityHeading = true
    }

    private fun configureButton(view: TextView) = with(view) {
        textSize = 14f
        typeface = medium
        gravity = Gravity.CENTER
        minHeight = dp(48)
        minimumHeight = dp(48)
        minWidth = dp(48)
        minimumWidth = dp(48)
        setPadding(dp(12), dp(8), dp(12), dp(8))
    }

    fun button(value: String, action: Action = Action.SECONDARY) = Button(activity).apply {
        text = value
        isAllCaps = false
        stateListAnimator = null
    }.themed {
        val (surface, ink) = when (action) {
            Action.PRIMARY -> palette.accent to palette.onAccent
            Action.DANGER -> palette.danger to palette.error
            Action.QUIET -> Color.TRANSPARENT to palette.ink
            Action.SECONDARY -> palette.control to palette.ink
        }
        val disabled = intArrayOf(-android.R.attr.state_enabled)
        setTextColor(ColorStateList(arrayOf(disabled, intArrayOf()), intArrayOf(palette.muted, ink)))
        background = ripple(surface, ink, disabled = palette.control)
        configureButton(this)
    }

    fun iconButton(icon: Int, label: String) = ImageButton(activity).apply {
        setImageResource(icon)
        scaleType = ImageView.ScaleType.FIT_CENTER
        contentDescription = label
        tooltipText = label
        minimumHeight = dp(48)
        minimumWidth = dp(48)
        isFocusable = true
    }.themed { styleIcon(this) }

    fun styleIcon(button: ImageButton, floating: Boolean = false) {
        val surface = if (floating) palette.elevated else palette.control
        val ink = if (floating) palette.accent else palette.ink
        button.imageTintList = ColorStateList.valueOf(ink)
        button.background = ripple(surface, ink, if (floating) 16 else 12,
            border = if (floating) palette.muted else Color.TRANSPARENT)
        if (floating) fitFloatingIcon(button, button.layoutParams.width)
        else dp(12).let { button.setPadding(it, it, it, it) }
    }

    fun fitFloatingIcon(button: ImageButton, size: Int) {
        val padding = ((size - dp(18)) / 2).coerceIn(0, dp(14))
        if (button.paddingLeft != padding) button.setPadding(padding, padding, padding, padding)
    }

    fun segments(label: String, choices: List<Triple<Int, String, Int>>, vertical: Boolean = false,
                 fullWidth: Boolean = true) = RadioGroup(activity).apply {
        orientation = if (vertical) LinearLayout.VERTICAL else LinearLayout.HORIZONTAL
        contentDescription = label
        for ((id, value, icon) in choices) {
            val segment = RadioButton(activity).apply {
                this.id = id
                isSaveEnabled = false
                text = value
                isAllCaps = false
                buttonDrawable = null
                if (icon != 0) setCompoundDrawablesWithIntrinsicBounds(0, icon, 0, 0)
                compoundDrawablePadding = dp(4)
            }.themed {
                val colors = ColorStateList(arrayOf(intArrayOf(android.R.attr.state_checked), intArrayOf()),
                    intArrayOf(palette.accent, palette.muted))
                setTextColor(colors)
                compoundDrawableTintList = colors
                background = ripple(Color.TRANSPARENT, palette.accent, 8, selected = palette.selected)
                configureButton(this)
                setPadding(dp(6), dp(8), dp(6), dp(8))
                if (vertical) {
                    gravity = Gravity.START or Gravity.CENTER_VERTICAL
                    setPadding(dp(16), dp(8), dp(16), dp(8))
                }
            }
            val params = if (vertical) RadioGroup.LayoutParams(-1, -2)
                else if (fullWidth) RadioGroup.LayoutParams(0, -1, 1f)
                else RadioGroup.LayoutParams(-2, -2)
            addView(segment, params)
        }
        setPadding(dp(4), dp(4), dp(4), dp(4))
    }.themed { background = shape(palette.control, 12) }

    fun RadioGroup.onSegmentSelected(onSelected: (Int) -> Unit) {
        setOnCheckedChangeListener { group, id ->
            // RadioGroup.check also notifies listeners when it unchecks the previous option.
            if (group.findViewById<RadioButton>(id)?.isChecked == true) onSelected(id)
        }
    }

    fun settingSwitch(label: String, checked: Boolean, onChanged: (Boolean) -> Unit) =
        Switch(activity).apply {
            text = label
            textSize = 15f
            minHeight = dp(48)
            isChecked = checked
            switchPadding = dp(16)
            setOnCheckedChangeListener { _, value -> onChanged(value) }
        }.themed {
            setTextColor(palette.ink)
            val states = arrayOf(intArrayOf(android.R.attr.state_checked), intArrayOf())
            thumbTintList = ColorStateList(states, intArrayOf(palette.accent, palette.muted))
            trackTintList = ColorStateList(states, intArrayOf(palette.selected, palette.line))
            background = ripple(Color.TRANSPARENT, palette.ink, 8)
        }

    fun spinner(values: List<String>, selected: Int, label: String) = Spinner(activity).apply {
        contentDescription = label
        minimumHeight = dp(48)
        adapter = object : ArrayAdapter<String>(activity, android.R.layout.simple_spinner_dropdown_item, values.toMutableList()) {
            override fun getView(position: Int, convertView: View?, parent: ViewGroup) = row(position, convertView, false)
            override fun getDropDownView(position: Int, convertView: View?, parent: ViewGroup) = row(position, convertView, true)
            private fun row(position: Int, recycled: View?, dropdown: Boolean) =
                (recycled as? TextView ?: TextView(activity)).apply {
                    text = if (dropdown) getItem(position) else activity.getString(R.string.dropdown_selection, getItem(position))
                    textSize = 14f
                    gravity = Gravity.CENTER_VERTICAL
                    minHeight = dp(48)
                    setTextColor(palette.ink)
                    setPadding(dp(12), dp(8), dp(12), dp(8))
                    background = if (dropdown) ripple(palette.control, palette.ink, 8) else null
                }
        }
        setSelection(selected)
    }.themed {
        background = ripple(palette.control, palette.ink, border = palette.line)
        setPopupBackgroundDrawable(shape(palette.elevated, 12, palette.line))
        (adapter as ArrayAdapter<*>).notifyDataSetChanged()
    }

    fun addressInput(label: String) = EditText(activity).apply {
        hint = label
        contentDescription = label
        inputType = android.text.InputType.TYPE_CLASS_TEXT or
            android.text.InputType.TYPE_TEXT_VARIATION_URI or android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
        setSingleLine()
        minHeight = dp(48)
        textSize = 15f
    }.themed {
        setTextColor(palette.ink)
        setHintTextColor(palette.muted)
        textCursorDrawable = shape(palette.accent, 1).apply { setSize(dp(2), dp(20)) }
        background = ripple(palette.control, palette.ink, border = palette.line)
        setPadding(dp(12), dp(8), dp(12), dp(8))
    }

    fun column(padding: Int = 0) = LinearLayout(activity).apply {
        orientation = LinearLayout.VERTICAL
        setPadding(dp(padding), dp(padding), dp(padding), dp(padding))
    }

    fun row() = LinearLayout(activity).apply { gravity = Gravity.CENTER_VERTICAL }

    fun LinearLayout.add(view: View, top: Int = 0, bottom: Int = 0) =
        addView(view, LinearLayout.LayoutParams(-1, -2).apply {
            topMargin = dp(top)
            bottomMargin = dp(bottom)
        })

    fun divider() = View(activity).apply {
        layoutParams = LinearLayout.LayoutParams(-1, dp(1)).apply { topMargin = dp(12); bottomMargin = dp(12) }
    }.themed { setBackgroundColor(palette.divider) }

    fun card(padding: Int = 20, elevated: Boolean = false) = column(padding).themed {
        background = shape(if (elevated) palette.elevated else palette.card, if (elevated) 16 else 20, palette.line)
    }

    fun settingSelector(title: String, description: String, selector: Spinner) = column().apply {
        val labels = column().apply {
            add(heading(title, 15f))
            add(text(description, 13f, secondary = true), top = 4)
        }
        add(labels)
        add(selector, top = 8)
        var inline = false
        addOnLayoutChangeListener { _, left, _, right, _, _, _, _, _ ->
            val fits = right - left >= dp(460) && activity.resources.configuration.fontScale <= 1.3f
            if (inline != fits) {
                inline = fits
                orientation = if (fits) LinearLayout.HORIZONTAL else LinearLayout.VERTICAL
                gravity = if (fits) Gravity.CENTER_VERTICAL else Gravity.TOP
                labels.layoutParams = if (fits) LinearLayout.LayoutParams(0, -2, 1f) else LinearLayout.LayoutParams(-1, -2)
                selector.layoutParams = LinearLayout.LayoutParams(if (fits) dp(200) else -1, -2).apply {
                    if (fits) marginStart = dp(16) else topMargin = dp(8)
                }
            }
        }
    }

    @Suppress("DEPRECATION") // Dialogs resize their scrollable content when the keyboard opens.
    fun dialog(title: String, message: String?, configure: DisplayUi.(LinearLayout, Dialog) -> Unit) {
        val dialog = Dialog(activity, palette.dialogTheme)
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE)
        val ui = DisplayUi(activity, palette)
        val refresh = { ui.applyPalette(palette) }
        themeUpdates.add(refresh)
        dialog.setOnDismissListener { themeUpdates.remove(refresh) }
        with(ui) {
            val layout = column(24).themed { background = shape(palette.elevated, 24, palette.line) }
            layout.add(heading(title, 20f))
            if (message != null) layout.add(text(message, 14f, secondary = true), top = 8)
            configure(layout, dialog)
            val scroll = ScrollView(activity).apply {
                isFillViewport = false
                addView(layout, ViewGroup.LayoutParams(-1, -2))
            }
            dialog.setContentView(scroll)
        }
        dialog.window?.apply {
            setBackgroundDrawableResource(android.R.color.transparent)
            addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND)
            setDimAmount(0.52f)
            setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE)
        }
        dialog.show()
        val window = activity.windowManager.currentWindowMetrics
        val insets = window.windowInsets.getInsetsIgnoringVisibility(WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout())
        val width = minOf(dp(384), (window.bounds.width() - insets.left - insets.right - dp(48)).coerceAtLeast(dp(160)))
        dialog.window?.setLayout(width, ViewGroup.LayoutParams.WRAP_CONTENT)
    }
}
