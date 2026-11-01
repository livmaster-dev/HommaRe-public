// GameKit.kt - the game's own interface pieces as backgrounds, as
// GameKit.swift has them (plan C): frames, buttons, fields and picture
// frames cut from the player's install by 9-slice, as the game itself draws
// them on a phone (1 texel of the game's interface is about 0.56 dp). Where
// the install lacks a texture the flat Theme look stays (drawn under the
// texture until it is read).
package dev.recompkit.screens

import android.content.Context
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import kotlin.concurrent.thread
import kotlin.math.roundToInt

/**
 * A texture made resizable: its frame in the texture, the strips packed
 * together where the game's art draws something in the middle (a gold
 * button's arrow), the border widths in texels, its scale, and whether its
 * middle is dropped (a frame over a picture, or over its own fill).
 */
data class NineSpec(
    val ref: String,
    val crop: IntArray? = null,
    val cols: List<IntRange>? = null,
    val rows: List<IntRange>? = null,
    /** Left, top, right, bottom, in texels of the cut picture. */
    val insets: List<Int>,
    val dpPerPx: Float = 0.56f,
    val clearCenter: Boolean = false,
) {
    val key: String
        get() = "nine:$ref:${crop?.joinToString(",")}:$cols:$rows:$insets:$clearCenter"
    override fun equals(other: Any?) = other is NineSpec && other.key == key
    override fun hashCode() = key.hashCode()
}

/** The set, as plan C's table gives it (all three games share these files). */
object Kit {
    /** Whether the set has been read: views are composed again once it is. */
    var ready by mutableStateOf(false)
    private var warming = false

    /** The ornate frame (TownInfo): main menu columns and the long lists. */
    val ornate = NineSpec("UI/TownInfo/Back.(Texture).xdb", intArrayOf(3, 1, 448, 725),
                          insets = listOf(48, 85, 50, 50), dpPerPx = 0.55f, clearCenter = true)
    val ornateFill = NineSpec("UI/TownInfo/Back.(Texture).xdb", intArrayOf(63, 241, 290, 400),
                              insets = listOf(0, 0, 0, 0), dpPerPx = 0.55f)
    /** The parchment sheet (ChangeProfile): panels, dialogs. */
    val sheet = NineSpec("UI/MainMenu2/ChangeProfile/ChangeProfile.(Texture).xdb", intArrayOf(2, 1, 497, 463),
                         insets = listOf(36, 36, 30, 34), dpPerPx = 0.55f, clearCenter = true)
    val sheetFill = NineSpec("UI/MainMenu2/ChangeProfile/ChangeProfile.(Texture).xdb", intArrayOf(52, 43, 280, 86),
                             insets = listOf(0, 0, 0, 0), dpPerPx = 0.55f)

    /** The khaki button (most buttons), its three strips packed to 37x37. */
    fun khaki(pressed: Boolean) = NineSpec(
        "UI/Common/Button_136x49/${if (pressed) "Pushed" else "Active"}.(Texture).xdb",
        cols = listOf(0 until 18, 60 until 61, 118 until 136), rows = listOf(0 until 18, 24 until 25, 31 until 49),
        insets = listOf(18, 18, 18, 18), dpPerPx = 0.556f)

    /** The gold button (a screen's main action), packed past its arrow. */
    fun gold(pressed: Boolean) = NineSpec(
        "Textures/Interface/FortHill/CreatureCountHolder/Button/Background" +
            (if (pressed) "YellowPressed" else "Yellow") + ".(Texture).xdb",
        cols = listOf(0 until 14, 16 until 17, 44 until 58), rows = listOf(0 until 13, 16 until 17, 21 until 34),
        insets = listOf(14, 13, 14, 13), dpPerPx = 0.69f)

    /** A field: text input, the chosen row. */
    val field = NineSpec("UI/GameOptions/Templates/ComboBox/Combo.(Texture).xdb", insets = listOf(8, 8, 8, 8),
                         dpPerPx = 0.625f)
    /** A picture's frame (map preview, save picture), its middle open. */
    val pictureFrame = NineSpec("Textures/MissionObjectives/QuestName/QuestName/Normal.xdb",
                                insets = listOf(12, 12, 12, 12), dpPerPx = 0.5f, clearCenter = true)
    /** The options' check box, empty, and the gold tick drawn over it. */
    val checkBox = NineSpec("UI/GameOptions/Templates/CheckBox/Button_0_Normal.(Texture).xdb",
                            intArrayOf(0, 0, 25, 25), insets = listOf(8, 8, 8, 8), dpPerPx = 0.7f)
    const val checkMark = "Textures/Interface/MPCreate/Options/Check.(Texture).xdb"
    const val dropIcon = "UI/GameOptions/Templates/ComboBox/ListIconBtn.(Texture).xdb"

    /** A round jog dial button: "Left", "Right", "Minus", "Plus". */
    fun jog(name: String) = "UI/Common/JogDial/Buttons/$name/Active.(Texture).xdb"

    /** The round "leave the screen" button. */
    fun exit(pressed: Boolean) = "UI/Common/JogDial/Buttons/Exit/${if (pressed) "Pushed" else "Active"}.(Texture).xdb"

    /** Everything a screen may show first, read off the main thread when the first native screen comes up. */
    fun warm(context: Context) {
        if (warming)
            return
        warming = true
        Theme.load(context)
        thread(name = "screens-kit") {
            for (spec in listOf(ornate, ornateFill, sheet, sheetFill, khaki(false), khaki(true), gold(false),
                                gold(true), field, pictureFrame, checkBox))
                nine(spec)
            GameArt.image(exit(false))
            GameArt.image(exit(true))
            GameArt.image(checkMark)
            android.os.Handler(android.os.Looper.getMainLooper()).post { ready = true }
        }
    }

    /** A spec's picture: cut, packed, its middle cleared; null when the install lacks the texture. */
    fun nine(spec: NineSpec): ImageBitmap? {
        GameArt.cached(spec.key)?.let { return it }
        var (px, w, h) = GameArt.pixels(spec.ref, spec.crop) ?: return null
        val cols = spec.cols
        val rows = spec.rows
        if (cols != null && rows != null) {
            val nw = cols.sumOf { it.count() }
            val nh = rows.sumOf { it.count() }
            val out = IntArray(nw * nh)
            var oy = 0
            for (r in rows) for (y in r) {
                if (y >= h) continue
                var ox = 0
                for (c in cols) for (x in c) {
                    if (x >= w) continue
                    out[oy * nw + ox] = px[y * w + x]
                    ox++
                }
                oy++
            }
            px = out
            w = nw
            h = nh
        }
        if (spec.clearCenter) {
            val (l, t, r, b) = spec.insets
            if (w > l + r && h > t + b)
                for (y in t until h - b) for (x in l until w - r)
                    px[y * w + x] = 0
        }
        val img = android.graphics.Bitmap.createBitmap(px, w, h, android.graphics.Bitmap.Config.ARGB_8888)
            .asImageBitmap()
        GameArt.store(spec.key, img)
        return img
    }
}

/** A 9-slice of `img` over the whole of this DrawScope, its borders `insets` texels at `dpPerPx`. */
fun DrawScope.nine(img: ImageBitmap, spec: NineSpec) {
    val (l, t, r, b) = spec.insets
    val s = spec.dpPerPx * density
    val dl = (l * s).roundToInt()
    val dt = (t * s).roundToInt()
    val dr = (r * s).roundToInt()
    val db = (b * s).roundToInt()
    val W = size.width.roundToInt()
    val H = size.height.roundToInt()
    val iw = img.width
    val ih = img.height
    val sx = intArrayOf(0, l, iw - r, iw)
    val sy = intArrayOf(0, t, ih - b, ih)
    val dx = intArrayOf(0, dl, W - dr, W)
    val dy = intArrayOf(0, dt, H - db, H)
    for (j in 0..2) for (i in 0..2) {
        val sw = sx[i + 1] - sx[i]
        val sh = sy[j + 1] - sy[j]
        val dw = dx[i + 1] - dx[i]
        val dh = dy[j + 1] - dy[j]
        if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) continue
        drawImage(img, IntOffset(sx[i], sy[j]), IntSize(sw, sh), IntOffset(dx[i], dy[j]), IntSize(dw, dh))
    }
}

/** The spec drawn behind the content, or `fallback` while it is read or where the install lacks it. */
fun Modifier.nine(spec: NineSpec, fallback: DrawScope.() -> Unit = {}): Modifier = drawBehind {
    val img = if (Kit.ready) GameArt.cached(spec.key) else null
    if (img != null) nine(img, spec) else fallback()
}
