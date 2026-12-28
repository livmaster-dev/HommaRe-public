// GameArt.kt - the game's own pictures (faction icons, hero portraits,
// interface frames, map previews...) read from the player's install, as
// GameArt.swift reads them on iOS: the same pak reader and DDS decoder. The
// game side names a texture by its path inside the paks
// ("/Textures/Icons/Heroes/Godric.(Texture).xdb", or the .dds itself).
package dev.recompkit.screens

import android.graphics.Bitmap
import android.system.Os
import android.util.LruCache
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import java.io.File
import java.io.RandomAccessFile
import java.util.zip.Inflater

/** One pak of the install: a plain zip (stored or deflated, no zip64), names compared without case. */
class PakArchive private constructor(private val file: File, private val entries: Map<String, Entry>) {
    private class Entry(val method: Int, val packed: Int, val size: Int, val local: Long)

    fun read(path: String): ByteArray? {
        val e = entries[path.lowercase()] ?: return null
        return try {
            RandomAccessFile(file, "r").use { f ->
                val head = ByteArray(30)
                f.seek(e.local)
                f.readFully(head)
                if (u32(head, 0) != 0x04034b50L)
                    return null
                f.seek(e.local + 30 + u16(head, 26) + u16(head, 28))
                val raw = ByteArray(e.packed)
                f.readFully(raw)
                when (e.method) {
                    0 -> raw
                    8 -> {
                        val out = ByteArray(e.size)
                        val inf = Inflater(true)
                        inf.setInput(raw)
                        val n = inf.inflate(out)
                        inf.end()
                        if (n == e.size) out else null
                    }
                    else -> null
                }
            }
        } catch (x: Exception) {
            null
        }
    }

    companion object {
        fun u16(b: ByteArray, at: Int) = (b[at].toInt() and 0xff) or ((b[at + 1].toInt() and 0xff) shl 8)
        fun u32(b: ByteArray, at: Int) = (u16(b, at).toLong()) or (u16(b, at + 2).toLong() shl 16)

        fun open(file: File): PakArchive? = try {
            RandomAccessFile(file, "r").use { f ->
                val end = f.length()
                if (end < 22)
                    return null
                // The end-of-central-directory record: within the last 64 KiB + 22.
                val tailLen = minOf(end, 65557L).toInt()
                val tail = ByteArray(tailLen)
                f.seek(end - tailLen)
                f.readFully(tail)
                var eocd = -1
                var i = tail.size - 22
                while (i >= 0) {
                    if (u32(tail, i) == 0x06054b50L) {
                        eocd = i
                        break
                    }
                    i--
                }
                if (eocd < 0)
                    return null
                val cdSize = u32(tail, eocd + 12).toInt()
                val cdOffset = u32(tail, eocd + 16)
                if (cdOffset == 0xffffffffL || cdOffset + cdSize > end)
                    return null
                val cd = ByteArray(cdSize)
                f.seek(cdOffset)
                f.readFully(cd)
                val entries = HashMap<String, Entry>()
                var p = 0
                while (p + 46 <= cd.size && u32(cd, p) == 0x02014b50L) {
                    val nameLen = u16(cd, p + 28)
                    val extraLen = u16(cd, p + 30)
                    val commentLen = u16(cd, p + 32)
                    if (p + 46 + nameLen > cd.size)
                        break
                    val name = String(cd, p + 46, nameLen, Charsets.UTF_8).lowercase()
                    entries[name] = Entry(u16(cd, p + 10), u32(cd, p + 20).toInt(), u32(cd, p + 24).toInt(),
                                          u32(cd, p + 42))
                    p += 46 + nameLen + extraLen + commentLen
                }
                if (entries.isEmpty()) null else PakArchive(file, entries)
            }
        } catch (x: Exception) {
            null
        }
    }
}

/**
 * The paks of the install the game runs from (RECOMP_GAME_ROOT, set by the
 * host): the folders the game mounts (RECOMP_NATIVE_PAK_DIRS), then the user
 * maps in Maps/, a later one overriding an earlier one, and the decoded
 * pictures, kept while the app runs.
 */
object GameArt {
    private var paks: List<PakArchive>? = null
    private val paths = HashMap<String, String>()
    /** Decoded pictures by reference (and crop), dropped oldest-first past 48 MB. */
    private val cache = object : LruCache<String, ImageBitmap>(48 shl 20) {
        override fun sizeOf(key: String, value: ImageBitmap) = value.width * value.height * 4
    }
    /** The interface pieces cut from textures (GameKit.kt): a few MB, never dropped. */
    private val kit = HashMap<String, ImageBitmap>()
    private val lock = Any()

    fun cached(key: String): ImageBitmap? = synchronized(lock) { kit[key] }
    fun store(key: String, image: ImageBitmap) = synchronized(lock) { kit[key] = image }

    /** The game's environment, set by the native side after the process started. */
    private fun env(name: String): String? = try {
        Os.getenv(name)
    } catch (x: Exception) {
        null
    }

    private fun archives(): List<PakArchive> {
        paks?.let { return it }
        val found = ArrayList<PakArchive>()
        val root = env("RECOMP_GAME_ROOT")
        if (root != null) {
            val base = File(root)
            val dirs = env("RECOMP_NATIVE_PAK_DIRS")?.split(",") ?: listOf("data", "DataLS")
            for (dir in dirs) {
                val d = base.listFiles()?.firstOrNull { it.name.equals(dir, ignoreCase = true) } ?: continue
                val names = d.listFiles()?.filter { it.name.lowercase().endsWith(".pak") } ?: continue
                val sorted = names.sortedWith { a, b ->
                    val la = a.name.lowercase()
                    val lb = b.name.lowercase()
                    when {
                        la == "data.pak" && lb != "data.pak" -> -1
                        lb == "data.pak" && la != "data.pak" -> 1
                        else -> la.compareTo(lb)
                    }
                }
                found += sorted.mapNotNull { PakArchive.open(it) }
            }
            // User maps (Maps/*.h5m, zips like the paks): their thumbnails are read from inside.
            base.listFiles()?.firstOrNull { it.name.equals("Maps", ignoreCase = true) }?.listFiles()
                ?.filter { it.name.lowercase().endsWith(".h5m") }?.sortedBy { it.name }
                ?.mapNotNull { PakArchive.open(it) }?.let { found += it }
        }
        paks = found
        return found
    }

    private fun bare(ref: String): String {
        var p = ref.substringBefore('#')
        while (p.startsWith("/"))
            p = p.substring(1)
        return p
    }

    /** A file of the paks (a description, a text), the last pak's copy. */
    fun file(ref: String): ByteArray? {
        val path = bare(ref)
        synchronized(lock) {
            for (pak in archives().asReversed())
                pak.read(path)?.let { return it }
        }
        return null
    }

    /** A text file of the game (UTF-16 with its BOM), its markup left out. */
    fun text(ref: String): String? {
        val data = file(ref) ?: return null
        val s = if (data.size >= 2 && ((data[0] == 0xff.toByte() && data[1] == 0xfe.toByte()) ||
                                       (data[0] == 0xfe.toByte() && data[1] == 0xff.toByte())))
            String(data, Charsets.UTF_16)
        else
            String(data, Charsets.UTF_8)
        return plain(s)
    }

    /** The game's markup taken out: tags go, line breaks close up. */
    fun plain(s: String): String {
        val out = StringBuilder()
        var inTag = false
        for (ch in s) {
            when {
                ch == '<' -> inTag = true
                ch == '>' -> inTag = false
                !inTag && ch != '\r' -> out.append(ch)
            }
        }
        return out.toString().trim()
    }

    /** A pak path of a texture reference: a Texture description's picture beside it. */
    private fun pakPath(ref: String): String {
        var p = bare(ref)
        if (p.lowercase().endsWith(".xdb"))
            p = p.dropLast(4) + ".dds"
        return p
    }

    /** A texture reference's picture: an .xdb names it in <DestName href>, relative to its folder. */
    private fun picturePath(ref: String): String {
        val p = bare(ref)
        if (!p.lowercase().endsWith(".xdb"))
            return pakPath(ref)
        val xml = file(p)?.toString(Charsets.UTF_8) ?: return pakPath(ref)
        val at = xml.indexOf("<DestName href=\"")
        if (at < 0)
            return pakPath(ref)
        val start = at + "<DestName href=\"".length
        val end = xml.indexOf('"', start)
        if (end <= start)
            return pakPath(ref)
        val dest = xml.substring(start, end)
        if (dest.startsWith("/"))
            return dest.trimStart('/')
        val folder = p.substringBeforeLast('/', "")
        return if (folder.isEmpty()) dest else "$folder/$dest"
    }

    /** The picture, cropped to (x, y, w, h) when given; null when the install has no such texture. */
    fun image(ref: String, crop: IntArray? = null): ImageBitmap? {
        val key = if (crop != null) "$ref@${crop.joinToString(",")}" else ref
        cache.get(key)?.let { return it }
        val path = synchronized(lock) { paths[ref] } ?: picturePath(ref).also { synchronized(lock) { paths[ref] = it } }
        synchronized(lock) {
            for (pak in archives().asReversed()) {
                val data = pak.read(path) ?: continue
                val bmp = Dds.decode(data, crop)
                if (bmp == null) {
                    println("[screens] art: $path does not decode (${data.size} bytes)")
                    return null
                }
                val img = bmp.asImageBitmap()
                cache.put(key, img)
                return img
            }
        }
        println("[screens] art: $path is in none of ${archives().size} archives")
        return null
    }

    /** RGBA rows of a picture, for cutting (GameKit.kt). */
    fun pixels(ref: String, crop: IntArray? = null): Triple<IntArray, Int, Int>? {
        val path = synchronized(lock) { paths[ref] } ?: picturePath(ref).also { synchronized(lock) { paths[ref] = it } }
        synchronized(lock) {
            for (pak in archives().asReversed()) {
                val data = pak.read(path) ?: continue
                return Dds.argb(data, crop)
            }
        }
        return null
    }
}

/** DirectDraw Surface textures as the game ships them: DXT1, DXT3 and DXT5, or masked pixels. */
object Dds {
    fun decode(d: ByteArray, crop: IntArray?): Bitmap? {
        val (px, w, h) = argb(d, crop) ?: return null
        return Bitmap.createBitmap(px, w, h, Bitmap.Config.ARGB_8888)
    }

    /** ARGB pixels (not premultiplied) cut to `crop` (x, y, w, h), else to the opaque ones. */
    fun argb(d: ByteArray, crop: IntArray?): Triple<IntArray, Int, Int>? {
        if (d.size < 128 || PakArchive.u32(d, 0) != 0x20534444L)
            return null
        val height = PakArchive.u32(d, 12).toInt()
        val width = PakArchive.u32(d, 16).toInt()
        val pfFlags = PakArchive.u32(d, 80)
        val fourCC = PakArchive.u32(d, 84)
        val bits = PakArchive.u32(d, 88).toInt()
        if (width <= 0 || height <= 0 || width > 8192 || height > 8192)
            return null
        val px = IntArray(width * height)
        val ok = if (pfFlags and 0x4L != 0L) {
            when (fourCC) {
                0x31545844L -> blocks(d, width, height, 1, px)
                0x33545844L -> blocks(d, width, height, 3, px)
                0x35545844L -> blocks(d, width, height, 5, px)
                else -> false
            }
        } else {
            masked(d, width, height, bits, PakArchive.u32(d, 92), PakArchive.u32(d, 96), PakArchive.u32(d, 100),
                   if (pfFlags and 0x1L != 0L) PakArchive.u32(d, 104) else 0L, px)
        }
        if (!ok)
            return null
        var cx: Int
        var cy: Int
        var cw: Int
        var ch: Int
        if (crop != null) {
            cx = crop[0]; cy = crop[1]; cw = crop[2]; ch = crop[3]
        } else {
            val b = opaque(px, width, height)
            cx = b[0]; cy = b[1]; cw = b[2]; ch = b[3]
        }
        cx = minOf(cx, width - 1)
        cy = minOf(cy, height - 1)
        cw = minOf(cw, width - cx)
        ch = minOf(ch, height - cy)
        val out = IntArray(cw * ch)
        for (y in 0 until ch)
            System.arraycopy(px, (y + cy) * width + cx, out, y * cw, cw)
        return Triple(out, cw, ch)
    }

    private fun opaque(px: IntArray, w: Int, h: Int): IntArray {
        var minX = w
        var minY = h
        var maxX = -1
        var maxY = -1
        for (y in 0 until h)
            for (x in 0 until w)
                if (px[y * w + x] ushr 24 != 0) {
                    if (x < minX) minX = x
                    if (x > maxX) maxX = x
                    if (y < minY) minY = y
                    if (y > maxY) maxY = y
                }
        return if (maxX < 0) intArrayOf(0, 0, w, h) else intArrayOf(minX, minY, maxX - minX + 1, maxY - minY + 1)
    }

    private fun argbOf(r: Int, g: Int, b: Int, a: Int) = (a shl 24) or (r shl 16) or (g shl 8) or b

    private fun blocks(s: ByteArray, w: Int, h: Int, kind: Int, px: IntArray): Boolean {
        val blockBytes = if (kind == 1) 8 else 16
        val bw = (w + 3) / 4
        val bh = (h + 3) / 4
        if (s.size < 128 + bw * bh * blockBytes)
            return false
        fun b(i: Int) = s[128 + i].toInt() and 0xff
        fun u16(i: Int) = b(i) or (b(i + 1) shl 8)
        val alpha = IntArray(16)
        val pr = IntArray(4)
        val pg = IntArray(4)
        val pb = IntArray(4)
        val pa = IntArray(4)
        var off = 0
        for (by in 0 until bh) for (bx in 0 until bw) {
            alpha.fill(255)
            var c = off
            if (kind == 3) {
                for (i in 0 until 16) {
                    val nib = (b(off + i / 2) shr ((i % 2) * 4)) and 0xf
                    alpha[i] = (nib shl 4) or nib
                }
                c += 8
            } else if (kind == 5) {
                val a0 = b(off)
                val a1 = b(off + 1)
                val table = IntArray(8)
                table[0] = a0
                table[1] = a1
                if (a0 > a1) {
                    for (i in 1..6) table[i + 1] = ((7 - i) * a0 + i * a1) / 7
                } else {
                    for (i in 1..4) table[i + 1] = ((5 - i) * a0 + i * a1) / 5
                    table[6] = 0
                    table[7] = 255
                }
                var bitsA = 0L
                for (i in 0 until 6) bitsA = bitsA or (b(off + 2 + i).toLong() shl (8 * i))
                for (i in 0 until 16) alpha[i] = table[((bitsA shr (3 * i)) and 7).toInt()]
                c += 8
            }
            val c0 = u16(c)
            val c1 = u16(c + 2)
            fun r(v: Int) = (v shr 11 and 31).let { (it shl 3) or (it shr 2) }
            fun g(v: Int) = (v shr 5 and 63).let { (it shl 2) or (it shr 4) }
            fun bl(v: Int) = (v and 31).let { (it shl 3) or (it shr 2) }
            pr[0] = r(c0); pg[0] = g(c0); pb[0] = bl(c0); pa[0] = 255
            pr[1] = r(c1); pg[1] = g(c1); pb[1] = bl(c1); pa[1] = 255
            if (c0 > c1 || kind != 1) {
                pr[2] = (2 * pr[0] + pr[1]) / 3; pg[2] = (2 * pg[0] + pg[1]) / 3; pb[2] = (2 * pb[0] + pb[1]) / 3
                pr[3] = (pr[0] + 2 * pr[1]) / 3; pg[3] = (pg[0] + 2 * pg[1]) / 3; pb[3] = (pb[0] + 2 * pb[1]) / 3
                pa[2] = 255; pa[3] = 255
            } else {
                pr[2] = (pr[0] + pr[1]) / 2; pg[2] = (pg[0] + pg[1]) / 2; pb[2] = (pb[0] + pb[1]) / 2
                pa[2] = 255
                pr[3] = 0; pg[3] = 0; pb[3] = 0; pa[3] = 0
            }
            val idx = b(c + 4).toLong() or (b(c + 5).toLong() shl 8) or (b(c + 6).toLong() shl 16) or
                (b(c + 7).toLong() shl 24)
            for (i in 0 until 16) {
                val x = bx * 4 + i % 4
                val y = by * 4 + i / 4
                if (x >= w || y >= h) continue
                val p = ((idx shr (2 * i)) and 3).toInt()
                px[y * w + x] = argbOf(pr[p], pg[p], pb[p], if (kind == 1) pa[p] else alpha[i])
            }
            off += blockBytes
        }
        return true
    }

    private fun masked(s: ByteArray, w: Int, h: Int, bits: Int, mr: Long, mg: Long, mb: Long, ma: Long,
                       px: IntArray): Boolean {
        if (bits != 16 && bits != 24 && bits != 32)
            return false
        val bpp = bits / 8
        if (s.size < 128 + w * h * bpp)
            return false
        fun channel(v: Long, mask: Long): Int {
            if (mask == 0L) return 255
            val shift = java.lang.Long.numberOfTrailingZeros(mask)
            val max = mask ushr shift
            return (((v and mask) ushr shift) * 255 + max / 2).div(max).toInt()
        }
        for (i in 0 until w * h) {
            var v = 0L
            for (k in 0 until bpp) v = v or ((s[128 + i * bpp + k].toLong() and 0xff) shl (8 * k))
            px[i] = argbOf(channel(v, mr), channel(v, mg), channel(v, mb), channel(v, ma))
        }
        return true
    }
}
