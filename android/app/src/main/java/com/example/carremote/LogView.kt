package com.example.carremote

import android.content.Context
import android.graphics.Color
import android.graphics.Typeface
import android.util.AttributeSet
import android.widget.ScrollView
import android.widget.TextView

/** Shows [AppLog] as it grows, keeping the newest line in sight. */
class LogView(context: Context, attrs: AttributeSet?) : ScrollView(context, attrs) {
    private val text = TextView(context).apply {
        typeface = Typeface.MONOSPACE
        textSize = 11f
        setTextColor(Color.LTGRAY)
    }

    init {
        addView(text)
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        AppLog.onChange = ::refresh
        refresh()
    }

    override fun onDetachedFromWindow() {
        AppLog.onChange = null
        super.onDetachedFromWindow()
    }

    private fun refresh() {
        text.text = AppLog.text()
        post { scrollTo(0, text.height) }
    }
}
