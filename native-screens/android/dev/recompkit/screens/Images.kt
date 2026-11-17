// Images.kt - the game's pictures in the views (GameArt.swift's GameImage,
// GameBanner and GameBackdrop, Theme.swift's MapPreview): read off the main
// thread, nothing (or a dim plate) until then or where the install lacks it.
package dev.recompkit.screens

import android.graphics.BitmapFactory
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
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
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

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
