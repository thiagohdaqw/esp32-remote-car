package com.example.carremote

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Rect
import android.os.Build
import android.util.AttributeSet
import android.view.MotionEvent
import android.view.View
import kotlin.math.min
import kotlin.math.roundToInt

/**
 * A slider that rests in the middle and springs back there when let go. It is vertical when
 * taller than wide, with positive up, and otherwise horizontal, with positive to the right.
 */
class SliderView(context: Context, attrs: AttributeSet?) : View(context, attrs) {
    /** -100..100, 0 while not touched. */
    var value = 0
        private set

    var onChange: () -> Unit = {}

    private val negativeLabel: String
    private val positiveLabel: String
    private val density = resources.displayMetrics.density
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { textAlign = Paint.Align.CENTER }

    private val vertical get() = height > width
    private val radius get() = min(width, height) / 2f
    private val thumbRadius get() = radius * 0.7f

    /** How far the thumb's center can move from the middle. */
    private val travel get() = (if (vertical) height else width) / 2f - radius

    init {
        val values = context.obtainStyledAttributes(attrs, R.styleable.SliderView)
        negativeLabel = values.getString(R.styleable.SliderView_negativeLabel).orEmpty()
        positiveLabel = values.getString(R.styleable.SliderView_positiveLabel).orEmpty()
        values.recycle()
    }

    @SuppressLint("ClickableViewAccessibility") // there is nothing to click
    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_MOVE -> moveTo(valueAt(event.x, event.y))
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> moveTo(0)
        }
        return true
    }

    private fun valueAt(x: Float, y: Float): Int {
        if (travel <= 0) return 0
        val offset = if (vertical) height / 2f - y else x - width / 2f
        return (offset / travel * 100).roundToInt().coerceIn(-100, 100)
    }

    private fun moveTo(new: Int) {
        if (new == value) return
        value = new
        invalidate()
        onChange()
    }

    /** Keeps a swipe that starts on the slider from being taken as the system's back gesture. */
    override fun onLayout(changed: Boolean, left: Int, top: Int, right: Int, bottom: Int) {
        super.onLayout(changed, left, top, right, bottom)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            systemGestureExclusionRects = listOf(Rect(0, 0, width, height))
        }
    }

    override fun onDraw(canvas: Canvas) {
        val middleX = width / 2f
        val middleY = height / 2f

        paint.color = TRACK
        canvas.drawRoundRect(0f, 0f, width.toFloat(), height.toFloat(), radius, radius, paint)

        val offset = travel * value / 100
        val x = if (vertical) middleX else middleX + offset
        val y = if (vertical) middleY - offset else middleY
        paint.color = THUMB
        canvas.drawCircle(x, y, thumbRadius, paint)

        paint.color = Color.WHITE
        paint.textSize = 18 * density
        val baseline = -(paint.ascent() + paint.descent()) / 2 // centers text on a point
        canvas.drawText(value.toString(), x, y + baseline, paint)

        // The labels sit at the ends of the track, under the thumb when it gets there
        if (value > -50) {
            val labelX = if (vertical) middleX else radius
            val labelY = if (vertical) height - radius else middleY
            canvas.drawText(negativeLabel, labelX, labelY + baseline, paint)
        }
        if (value < 50) {
            val labelX = if (vertical) middleX else width - radius
            val labelY = if (vertical) radius else middleY
            canvas.drawText(positiveLabel, labelX, labelY + baseline, paint)
        }
    }

    private companion object {
        val TRACK = Color.rgb(66, 66, 66)
        val THUMB = Color.rgb(30, 136, 229)
    }
}
