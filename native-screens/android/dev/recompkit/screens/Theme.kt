// Theme.kt - the look the native screens share, as Theme.swift and
// GameSheets.swift have it on iOS: the game's parchment sheet round a slate,
// its khaki and gold buttons, its fields, sized for a finger (nothing to press
// under 44 dp); the plan C type (OFL, the app carries it) for the words.
package dev.recompkit.screens

import android.content.Context
import android.graphics.Typeface
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.drawscope.inset
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.ImageShader
import androidx.compose.ui.graphics.ShaderBrush
import androidx.compose.ui.graphics.TileMode
import kotlin.math.hypot
import kotlin.math.roundToInt
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntRect
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.window.Popup
import androidx.compose.ui.window.PopupPositionProvider
import androidx.compose.ui.window.PopupProperties

object Theme {
    val panel = Color(0.16f, 0.12f, 0.09f, 0.94f)
    val well = Color(0.10f, 0.08f, 0.06f, 0.9f)
    val row = Color(0.22f, 0.17f, 0.12f)
    val rowSelected = Color(0.36f, 0.27f, 0.16f)
    val gold = Color(0.97f, 0.87f, 0.55f)
    val goldDim = Color(0.55f, 0.43f, 0.24f)
    val text = Color(0.95f, 0.90f, 0.81f)
    val textDim = Color(0.85f, 0.80f, 0.68f)
    val accent = Color(0.85f, 0.53f, 0.12f)
    val accentText = Color(0.18f, 0.10f, 0.03f)
    val khakiText = Color(0.97f, 0.87f, 0.55f)
    val goldText = Color(0.16f, 0.10f, 0.05f)
    val ink = Color(0.13f, 0.22f, 0.35f)
    val radius = 10.dp
    val touch = 44.dp

    /** The players' colours in the game's order (red, blue, green, yellow, orange, teal, purple, tan). */
    val players = listOf(
        Color(0.80f, 0.13f, 0.12f), Color(0.16f, 0.33f, 0.85f), Color(0.20f, 0.62f, 0.22f),
        Color(0.90f, 0.78f, 0.16f), Color(0.93f, 0.50f, 0.12f), Color(0.12f, 0.63f, 0.63f),
        Color(0.55f, 0.24f, 0.68f), Color(0.72f, 0.58f, 0.40f),
    )

    private var headingFamily: FontFamily = FontFamily.Serif
    private var bodyFamily: FontFamily = FontFamily.Serif
    private var mediumFamily: FontFamily = FontFamily.Serif
    private var boldFamily: FontFamily = FontFamily.Serif

    /** Plan C's type from the app's assets: Cormorant Garamond Bold Italic, Alegreya Italic. */
    fun load(context: Context) {
        fun font(file: String, wght: Int): FontFamily? = try {
            val tf = Typeface.Builder(context.assets, "native-screens-fonts/$file")
                .setFontVariationSettings("'wght' $wght").build()
            FontFamily(tf)
        } catch (e: Exception) {
            null
        }
        font("CormorantGaramond-Italic-Variable.ttf", 700)?.let { headingFamily = it }
        font("Alegreya-Italic-Variable.ttf", 400)?.let { bodyFamily = it }
        font("Alegreya-Italic-Variable.ttf", 500)?.let { mediumFamily = it }
        font("Alegreya-Italic-Variable.ttf", 700)?.let { boldFamily = it }
        grain = try {
            context.assets.open("native-screens-art/slate-grain-256.png").use {
                android.graphics.BitmapFactory.decodeStream(it)?.asImageBitmap()
            }
        } catch (e: Exception) {
            null
        }
    }

    /** The slate's grain tile (Slate), from the app's assets; without it the gradient and the vignette alone. */
    var grain: ImageBitmap? = null
        private set

    fun heading(size: Int, color: Color = gold) = TextStyle(fontFamily = headingFamily, fontSize = size.sp, color = color)
    fun body(size: Int, color: Color = text, weight: Int = 400) = TextStyle(
        fontFamily = if (weight >= 700) boldFamily else if (weight >= 500) mediumFamily else bodyFamily,
        fontSize = size.sp, color = color)
}

/** Text in one of the theme's styles; `lines` 1 cuts it with an ellipsis. */
@Composable
fun Label(text: String, style: TextStyle, modifier: Modifier = Modifier, lines: Int = Int.MAX_VALUE,
          align: TextAlign = TextAlign.Start) {
    BasicText(text, modifier, style = style.copy(textAlign = align), maxLines = lines,
              overflow = TextOverflow.Ellipsis)
}

private fun DrawScope.rounded(color: Color, radius: Dp, stroke: Float = 0f) {
    val r = CornerRadius(radius.toPx())
    if (stroke > 0)
        drawRoundRect(color, Offset(stroke / 2, stroke / 2), Size(size.width - stroke, size.height - stroke), r,
                      style = Stroke(stroke))
    else
        drawRoundRect(color, cornerRadius = r)
}

/**
 * A panel: the game's parchment sheet round our slate (plan C), or, where the
 * install lacks it, a thin gold edge round the slate.
 */
fun Modifier.panel(): Modifier = framed(Kit.sheet, PaddingValues(22.dp, 21.dp, 19.dp, 20.dp))

/**
 * A framed box: the frame, the slate under its open middle, the content
 * `inset` in. As FramedBackground on iOS: the slate reaches a little under the
 * frame's inner edge (whole pixels, so its grain stays sharp), dark and
 * opaque, so neither the scene shows between them nor light text is lost on
 * a bright one.
 */
fun Modifier.framed(frame: NineSpec, inset: PaddingValues): Modifier =
    this
        .drawWithCache {
            val k = frame.dpPerPx
            fun edge(i: Int) = ((frame.insets[i] * k - 2f).coerceAtLeast(0f)).dp.toPx().roundToInt().toFloat()
            val l = edge(0)
            val t = edge(1)
            val r = edge(2)
            val b = edge(3)
            val slate = Slate(Size((size.width - l - r).coerceAtLeast(0f), (size.height - t - b).coerceAtLeast(0f)))
            onDrawBehind {
                inset(l, t, r, b) { slate.draw(this) }
            }
        }
        .nine(frame) { rounded(Theme.goldDim, Theme.radius, 1.dp.toPx()) }
        .padding(inset)

/**
 * Our slate, as the fold design has it (the panels' middle, in place of the
 * game's gray stretched to their shape): nothing in it is stretched. A
 * vertical gradient, the grain tile (native-screens/art/slate-grain-256.png)
 * repeated at one pixel per screen pixel, and a round vignette (centre at
 * half the width and 40 % of the height, out to the farthest corner). Made
 * for one size (drawWithCache), drawn from the size's top left.
 */
class Slate(size: Size) {
    private val base = Brush.verticalGradient(0f to top, 0.5f to middle, 1f to bottom,
                                              startY = 0f, endY = size.height)
    private val grain = Theme.grain?.let { ShaderBrush(ImageShader(it, TileMode.Repeated, TileMode.Repeated)) }
    private val vignette: Brush? = run {
        val centre = Offset(size.width / 2, size.height * 0.4f)
        val radius = hypot(maxOf(centre.x, size.width - centre.x), maxOf(centre.y, size.height - centre.y))
        if (radius > 0f)
            Brush.radialGradient(0.45f to shade.copy(alpha = 0f), 1f to shade.copy(alpha = 0.6f),
                                 center = centre, radius = radius)
        else null
    }

    fun draw(scope: DrawScope) = with(scope) {
        drawRect(base)
        grain?.let { drawRect(it) }
        vignette?.let { drawRect(it) }
    }

    private companion object {
        val top = Color(0xFF3A3D41)
        val middle = Color(0xFF2B2D30)
        val bottom = Color(0xFF1C1D20)
        val shade = Color(0xFF08090A)
    }
}

/** A button's press state and its click. */
@Composable
private fun pressable(enabled: Boolean, onClick: () -> Unit): Pair<Modifier, Boolean> {
    val source = remember { MutableInteractionSource() }
    val pressed by source.collectIsPressedAsState()
    return Modifier.clickable(source, null, enabled = enabled, onClick = onClick) to pressed
}

/** The game's disabled buttons are black; ours stay the button, greyed. */
fun Modifier.gameDisabled(off: Boolean) = if (off) alpha(0.55f) else this

/** The screen's main action ("Create", "Start the game"): the game's gold button. */
@Composable
fun PrimaryButton(label: String, modifier: Modifier = Modifier, enabled: Boolean = true, onClick: () -> Unit) {
    val (click, pressed) = pressable(enabled, onClick)
    Box(
        modifier
            .heightIn(min = Theme.touch + 6.dp)
            .gameDisabled(!enabled)
            .nine(Kit.gold(pressed)) { rounded(Theme.accent.copy(alpha = if (pressed) 0.75f else 1f), Theme.radius) }
            .then(click)
            .padding(horizontal = 10.dp),
        contentAlignment = Alignment.Center,
    ) {
        Label(label, Theme.heading(20, Theme.goldText), lines = 1, align = TextAlign.Center)
    }
}

/** Any other button: the game's khaki button (gold when it is the chosen one). */
@Composable
fun PlateButton(modifier: Modifier = Modifier, selected: Boolean = false, enabled: Boolean = true,
                onClick: () -> Unit, content: @Composable BoxScope.() -> Unit) {
    val (click, pressed) = pressable(enabled, onClick)
    Box(
        modifier
            .heightIn(min = Theme.touch)
            .gameDisabled(!enabled)
            .nine(if (selected) Kit.gold(pressed) else Kit.khaki(pressed)) {
                rounded((if (selected) Theme.rowSelected else Theme.row).copy(alpha = if (pressed) 0.7f else 1f),
                        Theme.radius)
            }
            .then(click)
            .padding(horizontal = 12.dp),
        contentAlignment = Alignment.Center,
        content = content,
    )
}

@Composable
fun PlateButton(label: String, modifier: Modifier = Modifier, selected: Boolean = false, enabled: Boolean = true,
                onClick: () -> Unit) {
    PlateButton(modifier, selected, enabled, onClick) {
        Label(label, Theme.heading(18, if (selected) Theme.goldText else Theme.khakiText), lines = 1,
              align = TextAlign.Center)
    }
}

/** A main-menu button: a wide plate with a heading's type; Back plainer. */
@Composable
fun MenuButton(label: String, modifier: Modifier = Modifier, back: Boolean = false, selected: Boolean = false,
               enabled: Boolean = true, onClick: () -> Unit) {
    val (click, pressed) = pressable(enabled, onClick)
    Box(
        modifier
            .fillMaxWidth()
            .heightIn(min = if (back) Theme.touch else 47.5.dp)
            .gameDisabled(!enabled)
            .nine(if (selected) Kit.gold(pressed) else Kit.khaki(pressed)) {
                rounded(Theme.row.copy(alpha = if (pressed) 0.6f else 1f), Theme.radius)
                rounded(if (back) Theme.goldDim.copy(alpha = 0.5f) else Theme.goldDim, Theme.radius, 1.dp.toPx())
            }
            .then(click)
            .padding(horizontal = 8.dp),
        contentAlignment = Alignment.Center,
    ) {
        val color = if (selected) Theme.goldText else if (back) Theme.khakiText.copy(alpha = 0.8f) else Theme.khakiText
        Label(label, if (back) Theme.body(17, color, 500) else Theme.heading(20, color), lines = 1,
              align = TextAlign.Center)
    }
}

/** A field's look (text input, the chosen row): the game's ComboBox. */
fun Modifier.gameField(): Modifier = nine(Kit.field) {
    rounded(Theme.well, Theme.radius)
    rounded(Theme.goldDim, Theme.radius, 1.dp.toPx())
}

/** A game picture from the paks (GameImage.kt), or the dim placeholder. */
@Composable
fun BackButton(onClick: () -> Unit) {
    val (click, pressed) = pressable(true, onClick)
    Box(Modifier.size(Theme.touch + 4.dp).then(click), contentAlignment = Alignment.Center) {
        GameImage(Kit.exit(pressed), Modifier.fillMaxSize())
    }
}

/**
 * What the system Back does while this is composed: the one composed last
 * (a sheet over its screen) answers it, as the screen's own Back would.
 */
@Composable
fun BackAction(action: () -> Unit) {
    val store = LocalStore.current
    val latest = rememberUpdatedState(action)
    DisposableEffect(store) {
        store.backs.add(latest)
        onDispose { store.backs.remove(latest) }
    }
}

/** A screen's title row: the Back button and the game's title for it. */
@Composable
fun ScreenHeader(title: String, back: () -> Unit) {
    BackAction(back)
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
        BackButton(back)
        Label(title, Theme.heading(24).copy(shadow = androidx.compose.ui.graphics.Shadow(Color.Black, blurRadius = 4f)),
              lines = 1)
    }
}

/** A map's facts, label left and value right ("Players: 4 (free for all)"). */
@Composable
fun FactsGrid(facts: List<Pair<String, String>>, size: Int = 14) {
    Column(verticalArrangement = Arrangement.spacedBy(3.dp)) {
        for ((label, value) in facts)
            Row(Modifier.fillMaxWidth().padding(end = 3.dp)) {
                Label(label, Theme.body(size, Theme.textDim))
                Spacer(Modifier.weight(1f).widthIn(min = 8.dp))
                Label(value, Theme.body(size), align = TextAlign.End)
            }
    }
}

/** A switch row: its label, then the game's check box; a tap asks for the other value. */
@Composable
fun SwitchRow(label: String, on: Boolean, size: Int = 16, enabled: Boolean = true, toggle: (Boolean) -> Unit) {
    val (click, _) = pressable(enabled, { toggle(!on) })
    Row(
        Modifier.fillMaxWidth().heightIn(min = Theme.touch).then(click).alpha(if (enabled) 1f else 0.45f),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Label(label, Theme.body(size), Modifier.weight(1f), lines = 1)
        Spacer(Modifier.size(8.dp))
        Box(
            Modifier.size(36.dp, 34.dp).nine(Kit.checkBox) {
                rounded(Theme.row, 6.dp)
                rounded(Theme.goldDim, 6.dp, 1.dp.toPx())
            },
            contentAlignment = Alignment.Center,
        ) {
            if (on)
                GameImage(Kit.checkMark, Modifier.size(30.dp, 24.dp).padding(start = 2.dp, bottom = 2.dp))
        }
    }
}

/** A sheet over the screen: its title, the round Back, its content; a tap beside it closes it. */
@Composable
fun GameSheet(title: String, width: Dp = 520.dp, close: () -> Unit, content: @Composable ColumnScope.() -> Unit) {
    BackAction(close)
    Box(
        Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.4f)).clickable(
            remember { MutableInteractionSource() }, null, onClick = close),
        contentAlignment = Alignment.Center,
    ) {
        Column(
            Modifier.widthIn(max = width).padding(vertical = 10.dp).clickable(
                remember { MutableInteractionSource() }, null) {}.panel(),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Label(title, Theme.heading(22), Modifier.weight(1f), lines = 1)
                BackButton(close)
            }
            content()
        }
    }
}

/**
 * A sheet's own window over the whole screen, wherever it was opened from (a
 * Popup sits by its anchor otherwise): GameSheet centres itself in it. One
 * with a text field takes focus, for the keyboard.
 */
@Composable
fun SheetPopup(close: () -> Unit, focusable: Boolean = false, content: @Composable () -> Unit) {
    Popup(WholeWindow, close, PopupProperties(focusable = focusable)) { content() }
}

private object WholeWindow : PopupPositionProvider {
    override fun calculatePosition(anchorBounds: IntRect, windowSize: IntSize, layoutDirection: LayoutDirection,
                                   popupContentSize: IntSize) = IntOffset.Zero
}

/** A question: its text, Cancel (khaki) and the action (gold). */
@Composable
fun GameConfirm(title: String, message: String?, confirm: String, cancel: String, action: () -> Unit,
                close: () -> Unit) {
    GameSheet(title, 440.dp, close) {
        if (!message.isNullOrEmpty())
            Label(message, Theme.body(17), Modifier.fillMaxWidth(), align = TextAlign.Center)
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            PlateButton(cancel, Modifier.weight(1f), onClick = close)
            PrimaryButton(confirm, Modifier.weight(1f)) {
                action()
                close()
            }
        }
    }
}

/** A round box clipped as the game's pictures are. */
fun Modifier.pictureClip() = clip(RoundedCornerShape(3.dp))

/** A soft dark edge under a panel. */
fun Modifier.panelShadow() = shadow(6.dp, RoundedCornerShape(Theme.radius))
