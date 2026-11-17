// Images.kt - the game's pictures in the views (GameArt.swift's GameImage,
// GameBanner and GameBackdrop, Theme.swift's MapPreview): read off the main
// thread, nothing (or a dim plate) until then or where the install lacks it;
// and SlateBackdrop, the front-end screens' gray stone.
package dev.recompkit.screens

import android.graphics.BitmapFactory
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageShader
import androidx.compose.ui.graphics.ShaderBrush
import androidx.compose.ui.graphics.TileMode
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlin.math.hypot

/** A picture by reference, loaded in the background. */
@Composable
fun rememberGameImage(ref: String?, crop: IntArray? = null, fallback: String? = null): ImageBitmap? {
    var image by remember(ref) { mutableStateOf<ImageBitmap?>(null) }
    LaunchedEffect(ref) {
        image = if (ref.isNullOrEmpty()) null else withContext(Dispatchers.IO) {
            GameArt.image(ref, crop) ?: fallback?.let { GameArt.image(it, crop) }
        }
    }
    return image
}

/** A game picture by its texture reference; empty until it loads. */
@Composable
fun GameImage(ref: String?, modifier: Modifier = Modifier, crop: IntArray? = null, fill: Boolean = false,
              fallback: String? = null) {
    val image = rememberGameImage(ref, crop, fallback)
    Box(modifier) {
        if (image != null)
            Image(image, null, Modifier.fillMaxSize(), contentScale = if (fill) ContentScale.Crop else ContentScale.Fit)
    }
}

/** A game picture as a banner `height` tall, filling its width; no room at all without one. */
@Composable
fun GameBanner(ref: String?, height: Dp, fallback: String? = null, radius: Dp = 8.dp) {
    val image = rememberGameImage(ref, fallback = fallback) ?: return
    Image(image, null, Modifier.fillMaxWidth().height(height).clip(RoundedCornerShape(radius)),
          contentScale = ContentScale.Crop)
}

/** A game picture filling whatever space it is given, cropped; clear until it loads. */
@Composable
fun GameBackdrop(ref: String?, modifier: Modifier = Modifier) {
    val image = rememberGameImage(ref)
    Box(modifier) {
        if (image != null)
            Image(image, null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
    }
}

/**
 * The front-end screens' backdrop: gray slate in place of the game's art
 * (stretched to whatever shape the window has). Nothing in it is scaled to
 * the window, so it looks the same from 4:3 to 21:9 and on a nearly square
 * folding screen: a vertical gradient, the grain tile repeated at one pixel
 * per screen pixel, and a round vignette (centre at half the width and 40 %
 * of the height, out to the farthest corner). Drawn once per size, in a
 * layer of its own: neither the game's frames under it nor the panels over
 * it make it draw again.
 */
@Composable
fun SlateBackdrop(modifier: Modifier = Modifier) {
    Spacer(modifier.fillMaxSize().graphicsLayer().drawWithCache {
        val base = Brush.verticalGradient(0f to Slate.top, 0.5f to Slate.middle, 1f to Slate.bottom)
        val grain = Theme.grain?.let { ShaderBrush(ImageShader(it, TileMode.Repeated, TileMode.Repeated)) }
        val centre = Offset(size.width / 2, size.height * 0.4f)
        val radius = hypot(maxOf(centre.x, size.width - centre.x), maxOf(centre.y, size.height - centre.y))
        val vignette = if (radius > 0f)
            Brush.radialGradient(0.45f to Slate.shade.copy(alpha = 0f), 1f to Slate.shade.copy(alpha = 0.6f),
                                 center = centre, radius = radius)
        else null
        onDrawBehind {
            drawRect(base)
            if (grain != null)
                drawRect(grain)
            if (vignette != null)
                drawRect(vignette)
        }
    })
}

private object Slate {
    val top = Color(0xFF3A3D41)
    val middle = Color(0xFF2B2D30)
    val bottom = Color(0xFF1C1D20)
    val shade = Color(0xFF08090A)
}

/** The map's picture when the game gave one (in the paks, or a PNG it wrote), else a plate; in the game's frame. */
@Composable
fun MapPreview(path: String?, modifier: Modifier = Modifier) {
    val inPaks = path != null && (path.contains(".xdb") || path.endsWith(".dds"))
    var file by remember(path) { mutableStateOf<ImageBitmap?>(null) }
    if (!inPaks && !path.isNullOrEmpty())
        LaunchedEffect(path) {
            file = withContext(Dispatchers.IO) {
                if (path.endsWith(".bgra")) RawPicture.image(path)
                else BitmapFactory.decodeFile(path)?.asImageBitmap()
            }
        }
    Box(modifier.nine(Kit.pictureFrame) {}) {
        Box(Modifier.fillMaxSize().padding(3.dp).clip(RoundedCornerShape(3.dp)).background(Theme.well)) {
            if (inPaks)
                GameImage(path, Modifier.fillMaxSize(), fill = true)
            else
                file?.let { Image(it, null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop) }
        }
    }
}

/** A picture the game wrote as raw pixels (LoadGame.swift RawPicture): width and height as two
 *  little-endian 32-bit words, then the rows as B, G, R and an unused byte. */
object RawPicture {
    fun image(path: String): ImageBitmap? = try {
        val bytes = java.io.File(path).readBytes()
        val w = PakArchive.u32(bytes, 0).toInt()
        val h = PakArchive.u32(bytes, 4).toInt()
        if (w <= 0 || h <= 0 || bytes.size < 8 + w * h * 4)
            null
        else {
            val px = IntArray(w * h)
            var o = 8
            for (i in 0 until w * h) {
                val b = bytes[o].toInt() and 0xff
                val g = bytes[o + 1].toInt() and 0xff
                val r = bytes[o + 2].toInt() and 0xff
                px[i] = (0xff shl 24) or (r shl 16) or (g shl 8) or b
                o += 4
            }
            android.graphics.Bitmap.createBitmap(px, w, h, android.graphics.Bitmap.Config.ARGB_8888).asImageBitmap()
        }
    } catch (e: Exception) {
        null
    }
}
