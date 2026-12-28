// SkillWheel.kt - "skill_wheel" on Android: SkillWheel.swift's view in
// Compose. The game's skills and perks for one hero class as a wheel, over
// whatever the game shows (native/native_screens.c opens it from the control
// panel's "skill-wheel" command or the game's own wheel buttons; the game
// keeps drawing under it). Everything shown is the install's own: the skill
// table (GameMechanics/RefTables/Skills.xdb), the classes' chances to learn
// each skill (HeroClass.xdb), the names, descriptions and icons, read from the
// paks the game mounts (GameArt). Nothing here knows a rule of its own.
//
// As on iOS: the class's racial skill on top, its skills around the middle,
// the perks outward from their skill in rows by how deep they lie, the
// ultimate in the centre. A tap picks a skill or a perk, the panel beside the
// wheel says what it is, needs and opens; pinch or double-tap zooms. The hero
// the game sent rings what it has learnt (gold), could take next (green) and
// what a level-up offers (blue). The wheel is one canvas with one set of
// gestures, so a pinch that starts on an icon still zooms.
package dev.recompkit.screens

import android.util.Xml
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.gestures.detectTransformGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipPath
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.text.TextMeasurer
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import org.xmlpull.v1.XmlPullParser
import java.io.ByteArrayInputStream
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

// ---------------------------------------------------------------- the tables

/** A skill or a perk as the game names it: HERO_SKILL_... (a String) or its number (an Int). */
private fun skillRef(v: Any?): Any? = when (v) {
    is Number -> v.toInt()
    is String -> v.toIntOrNull() ?: v.takeIf { it.isNotEmpty() }
    else -> null
}

enum class SkillKind {
    SKILL, STANDARD, RACIAL, SPECIAL, ULTIMATE, OTHER;

    companion object {
        fun of(s: String) = when (s) {
            "SKILLTYPE_SKILL" -> SKILL
            "SKILLTYPE_STANDART_PERK" -> STANDARD
            "SKILLTYPE_CLASS_PERK" -> RACIAL
            "SKILLTYPE_SPECIAL_PERK" -> SPECIAL
            "SKILLTYPE_UINQUE_PERK", "SKILLTYPE_UNIQUE_PERK" -> ULTIMATE
            else -> OTHER
        }
    }
}

/** A row of Skills.xdb: a skill or a perk. */
class SkillRow(var id: String = "") {
    var kind = SkillKind.OTHER
    /** The skill a perk belongs to (BasicSkillID). */
    var basic = ""
    /** A racial skill's class (HeroClass; HERO_CLASS_NONE for the others'). */
    var owner = ""
    val textures = ArrayList<String>()
    val names = ArrayList<String>()
    val descriptions = ArrayList<String>()
    /** The perks (or skills) a class needs first, by class. */
    val needs = HashMap<String, List<String>>()

    /** The perk's icon (its second texture, the learnt look), or a skill's at its first level. */
    val icon: String?
        get() {
            if (kind == SkillKind.SKILL)
                return textures.drop(1).firstOrNull { it.isNotEmpty() } ?: textures.firstOrNull { it.isNotEmpty() }
            return if (textures.size > 1 && textures[1].isNotEmpty()) textures[1] else textures.firstOrNull { it.isNotEmpty() }
        }

    /** A skill's levels: those its table names. */
    val masteries: Int get() = if (kind == SkillKind.SKILL) max(1, names.count { it.isNotEmpty() }) else 1

    /** The table's slot for `mastery` (1 the first level). */
    fun slot(mastery: Int) = if (names.firstOrNull()?.isNotEmpty() == true) mastery - 1 else mastery

    /** The name: a skill's plain one (CommonName.txt beside its folder), else its first level's. Reads the paks. */
    fun name(): String {
        if (kind == SkillKind.SKILL) {
            val parts = names.firstOrNull()?.split('/')
            if (parts != null && parts.size >= 3) {
                val folder = parts[parts.size - 3]
                for (dir in listOf("CommonSkills", "UniqueSkills"))
                    GameArt.text("GameMechanics/Skill/$dir/$folder/CommonName.txt")?.takeIf { it.isNotEmpty() }
                        ?.let { return it }
            }
        }
        for (ref in names)
            if (ref.isNotEmpty())
                GameArt.text(ref)?.takeIf { it.isNotEmpty() }?.let { return it }
        return id.removePrefix("HERO_SKILL_").replace('_', ' ').lowercase()
            .split(' ').joinToString(" ") { w -> w.replaceFirstChar { it.uppercase() } }
    }

    /** A perk's description, or a skill's per level. Reads the paks. */
    fun details(): List<LevelText> {
        if (kind == SkillKind.SKILL)
            return descriptions.indices.mapNotNull { i ->
                val text = GameArt.text(descriptions[i]) ?: ""
                val title = if (i < names.size) GameArt.text(names[i]) ?: "" else ""
                if (text.isEmpty() && title.isEmpty()) null else LevelText(i, title, text)
            }
        return descriptions.mapNotNull { ref -> GameArt.text(ref)?.takeIf { it.isNotEmpty() }?.let { LevelText(0, "", it) } }
    }
}

class LevelText(val level: Int, val title: String, val text: String)

/** A row of HeroClass.xdb. */
class ClassRow(val id: String, val nameRef: String, val chances: List<Pair<String, Int>>)

/**
 * The rows of a table (objects/Item), each element by its path in the row:
 * `start` with the element's attributes, `end` with its text.
 */
private fun readTable(data: ByteArray, begin: () -> Unit, endRow: () -> Unit,
                      start: (List<String>, XmlPullParser) -> Unit, end: (List<String>, String) -> Unit): Boolean =
    try {
        val p = Xml.newPullParser()
        p.setInput(ByteArrayInputStream(data), null)
        val path = ArrayList<String>()
        val text = StringBuilder()
        fun row() = path.size == 3 && path[1] == "objects" && path[2] == "Item"
        fun inRow() = path.size > 3 && path[1] == "objects" && path[2] == "Item"
        var done = false
        while (!done) {
            when (p.next()) {
                XmlPullParser.START_TAG -> {
                    path.add(p.name)
                    text.setLength(0)
                    if (row()) begin() else if (inRow()) start(path.subList(3, path.size).toList(), p)
                }
                XmlPullParser.TEXT -> text.append(p.text)
                XmlPullParser.END_TAG -> {
                    if (row()) endRow() else if (inRow()) end(path.subList(3, path.size).toList(), text.toString().trim())
                    if (path.isNotEmpty())
                        path.removeAt(path.size - 1)
                    text.setLength(0)
                }
                XmlPullParser.END_DOCUMENT -> done = true
            }
        }
        true
    } catch (e: Exception) {
        println("[screens] skill wheel: a table does not read: $e")
        false
    }

private fun readSkills(data: ByteArray): List<SkillRow>? {
    val rows = ArrayList<SkillRow>()
    var row = SkillRow()
    var needClass = ""
    var needs = ArrayList<String>()
    val ok = readTable(data, { row = SkillRow() }, { if (row.id.isNotEmpty()) rows.add(row) }, { rel, p ->
        when (rel) {
            listOf("obj", "Texture", "Item") -> row.textures.add(p.getAttributeValue(null, "href") ?: "")
            listOf("obj", "NameFileRef", "Item") -> row.names.add(p.getAttributeValue(null, "href") ?: "")
            listOf("obj", "DescriptionFileRef", "Item") -> row.descriptions.add(p.getAttributeValue(null, "href") ?: "")
            listOf("obj", "SkillPrerequisites", "Item") -> {
                needClass = ""
                needs = ArrayList()
            }
        }
    }, { rel, t ->
        when (rel) {
            listOf("ID") -> row.id = t
            listOf("obj", "SkillType") -> row.kind = SkillKind.of(t)
            listOf("obj", "BasicSkillID") -> row.basic = t
            listOf("obj", "HeroClass") -> row.owner = t
            listOf("obj", "SkillPrerequisites", "Item", "Class") -> needClass = t
            listOf("obj", "SkillPrerequisites", "Item", "dependenciesIDs", "Item") -> if (t.isNotEmpty()) needs.add(t)
            listOf("obj", "SkillPrerequisites", "Item") -> if (needClass.isNotEmpty()) row.needs[needClass] = needs
        }
    })
    return if (ok) rows else null
}

private fun readClasses(data: ByteArray): List<ClassRow>? {
    val rows = ArrayList<ClassRow>()
    var id = ""
    var nameRef = ""
    var chances = ArrayList<Pair<String, Int>>()
    var skill = ""
    val ok = readTable(data, {
        id = ""
        nameRef = ""
        chances = ArrayList()
    }, { rows.add(ClassRow(id, nameRef, chances)) }, { rel, p ->
        if (rel == listOf("obj", "NameFileRef"))
            nameRef = p.getAttributeValue(null, "href") ?: ""
    }, { rel, t ->
        when (rel) {
            listOf("ID") -> id = t
            listOf("obj", "SkillsProbs", "Item", "SkillID") -> skill = t
            listOf("obj", "SkillsProbs", "Item", "Prob") -> chances.add(skill to (t.toIntOrNull() ?: 0))
        }
    })
    return if (ok) rows else null
}

/** The two tables, read once from the install. */
class SkillBook(val rows: Map<String, SkillRow>, val order: List<String>, val classes: List<ClassRow>,
                val classOrder: List<String>) {
    /** A class by the game's name or number (its place in HeroClass.xdb). */
    fun classID(ref: Any?): String? = when (ref) {
        is String -> ref
        is Int -> classOrder.getOrNull(ref)
        else -> null
    }

    /** A skill or perk by the game's name or number (its place in the table). */
    fun id(ref: Any?): String? = when (ref) {
        is String -> ref.takeIf { rows.containsKey(it) }
        is Int -> order.getOrNull(ref)
        else -> null
    }

    /** A class's name in the game's language. Reads the paks. */
    fun className(c: ClassRow): String {
        val ref = if (c.nameRef.startsWith("/")) c.nameRef else "GameMechanics/RefTables/" + c.nameRef
        GameArt.text(ref)?.takeIf { it.isNotEmpty() }?.let { return it }
        return c.id.removePrefix("HERO_CLASS_").lowercase().replaceFirstChar { it.uppercase() }
    }

    companion object {
        private var loaded = false
        private var book: SkillBook? = null

        /** The install's tables (null when it has none that read). */
        @Synchronized
        fun shared(): SkillBook? {
            if (loaded)
                return book
            loaded = true
            book = read()
            return book
        }

        private fun read(): SkillBook? {
            val skills = GameArt.file("GameMechanics/RefTables/Skills.xdb")
            val classes = GameArt.file("GameMechanics/RefTables/HeroClass.xdb")
            if (skills == null || classes == null) {
                println("[screens] skill wheel: no skill tables in the install")
                return null
            }
            val s = readSkills(skills)
            val c = readClasses(classes)
            if (s == null || c == null) {
                println("[screens] skill wheel: the skill tables do not read")
                return null
            }
            val rows = LinkedHashMap<String, SkillRow>()
            for (r in s)
                rows[r.id] = r
            val classRows = c.filter { it.id != "HERO_CLASS_NONE" && it.id.isNotEmpty() }
            println("[screens] skill wheel: ${rows.size} skills and perks, ${classRows.size} classes")
            return SkillBook(rows, s.map { it.id }, classRows, c.map { it.id })
        }
    }
}

// ------------------------------------------------------------ one class's wheel

/** A perk or skill on the wheel and where it sits. */
class WheelNode(val id: String, val row: SkillRow, val sector: Int,
                /** 0 a skill, 1... the perks' rows outward; the ultimate -1 (the centre). */
                val ring: Int, val angle: Double, val radius: Double,
                /** What the class needs first (perks or skills on this wheel). */
                val needs: List<String>)

/** Sizes in the wheel's own units (the view scales it to fit). */
class WheelGeometry(val sectors: Int) {
    val skillRadius = 170.0
    val firstRow = 258.0
    val rowStep = 44.0
    val width: Double get() = 2 * Math.PI / max(sectors, 1)

    /** The racial skill on top, the rest clockwise. */
    fun center(i: Int) = -Math.PI / 2 + i * width
    fun rowRadius(k: Int) = firstRow + k * rowStep

    /** How many perks a row holds in one skill's slice (a little under the gap let go). */
    fun capacity(k: Int) = max(1, (rowRadius(k) * width / (PERK_ICON + GAP) + 0.15).toInt())

    fun angle(sector: Int, index: Int, count: Int, radius: Double): Double {
        val step = min(width / max(count, 1), (PERK_ICON + GAP) / radius)
        return center(sector) + (index - (count - 1) / 2.0) * step
    }

    companion object {
        const val SKILL_ICON = 56.0
        const val PERK_ICON = 36.0
        const val ULTIMATE_ICON = 64.0
        const val GAP = 5.0
    }
}

class SkillWheel(val classID: String, val skills: List<String>, val chances: Map<String, Int>,
                 val nodes: Map<String, WheelNode>,
                 /** The order to draw in: skills, then perks row by row. */
                 val drawOrder: List<String>,
                 /** What needs each node (the reverse of `needs`). */
                 val opens: Map<String, List<String>>, val size: Double) {

    /** A node's place in the wheel's own units. */
    fun x(n: WheelNode) = size / 2 + n.radius * cos(n.angle)
    fun y(n: WheelNode) = size / 2 + n.radius * sin(n.angle)

    /** Everything `id` needs, all the way back. */
    fun chain(id: String): Set<String> {
        val out = HashSet<String>()
        val todo = ArrayList(nodes[id]?.needs ?: emptyList())
        while (todo.isNotEmpty()) {
            val n = todo.removeAt(todo.size - 1)
            if (out.add(n))
                todo += nodes[n]?.needs ?: emptyList()
        }
        return out
    }

    companion object {
        /**
         * The class's skills: those it has a chance at, or (the base game, with
         * no chances) the common ones and its racial one; the racial one first.
         */
        fun make(book: SkillBook, cls: ClassRow): SkillWheel {
            val rows = book.rows
            val chances = LinkedHashMap<String, Int>()
            for ((k, v) in cls.chances)
                if (!chances.containsKey(k))
                    chances[k] = v
            val skills = book.order.filter { id ->
                val r = rows[id]
                when {
                    r == null || r.kind != SkillKind.SKILL || id == "HERO_SKILL_NONE" -> false
                    cls.chances.isNotEmpty() -> (chances[id] ?: 0) > 0
                    else -> r.owner == cls.id || r.owner == "HERO_CLASS_NONE" || r.owner.isEmpty()
                }
            }.toMutableList()
            val racial = skills.indexOfFirst { rows[it]?.owner == cls.id }
            if (racial >= 0)
                skills.add(0, skills.removeAt(racial))
            val onWheel = skills.toSet()
            // A skill's own perks (standard, and the racial skill's), and those
            // its table lists the class for.
            val perks = ArrayList<String>()
            for (id in book.order) {
                val r = rows[id] ?: continue
                if (r.basic !in onWheel)
                    continue
                when (r.kind) {
                    SkillKind.STANDARD, SkillKind.RACIAL -> perks.add(id)
                    SkillKind.SPECIAL, SkillKind.ULTIMATE -> if (r.needs.containsKey(cls.id)) perks.add(id)
                    else -> {}
                }
            }
            val perkSet = perks.toSet()
            val perkIndex = HashMap<String, Int>()
            perks.forEachIndexed { i, p -> perkIndex.putIfAbsent(p, i) }
            fun needs(id: String) = (rows[id]?.needs?.get(cls.id) ?: emptyList()).filter { it in perkSet || it in onWheel }
            // How deep a perk lies: a skill's own perks 1, the others one past
            // the deepest perk they need.
            val depth = HashMap<String, Int>()
            fun depthOf(id: String, seen: Set<String>): Int {
                depth[id]?.let { return it }
                val r = rows[id] ?: return 1
                var d = 1
                if (r.kind != SkillKind.STANDARD && r.kind != SkillKind.RACIAL) {
                    val deeper = needs(id).filter { it in perkSet && it !in seen }.map { depthOf(it, seen + id) }
                    d = 1 + (deeper.maxOrNull() ?: 0)
                }
                depth[id] = d
                return d
            }
            for (p in perks)
                depthOf(p, emptySet())

            val geo = WheelGeometry(skills.size)
            val nodes = HashMap<String, WheelNode>()
            val drawOrder = ArrayList<String>()
            for ((i, s) in skills.withIndex()) {
                val r = rows[s] ?: continue
                nodes[s] = WheelNode(s, r, i, 0, geo.center(i), geo.skillRadius, emptyList())
                drawOrder.add(s)
            }
            var outer = geo.firstRow
            var ultimate: String? = null
            for ((i, s) in skills.withIndex()) {
                // The skill's perks by depth, then the table's order: each depth
                // starts a row, a row holds what fits on its arc.
                val mine = perks.filter { rows[it]?.basic == s && rows[it]?.kind != SkillKind.ULTIMATE }
                    .sortedWith(compareBy({ depth[it] ?: 1 }, { perkIndex[it] ?: 0 }))
                val placed = ArrayList<ArrayList<String>>()
                var rowDepth = 0
                for (p in mine) {
                    val d = depth[p] ?: 1
                    if (placed.isEmpty() || d > rowDepth || placed.last().size >= geo.capacity(placed.size - 1)) {
                        placed.add(ArrayList())
                        rowDepth = d
                    }
                    placed.last().add(p)
                }
                for ((k, line) in placed.withIndex()) {
                    val radius = geo.rowRadius(k)
                    outer = max(outer, radius)
                    for ((j, p) in line.withIndex()) {
                        val r = rows[p] ?: continue
                        nodes[p] = WheelNode(p, r, i, k + 1, geo.angle(i, j, line.size, radius), radius, needs(p))
                        drawOrder.add(p)
                    }
                }
                if (ultimate == null)
                    ultimate = perks.firstOrNull { rows[it]?.basic == s && rows[it]?.kind == SkillKind.ULTIMATE }
            }
            val u = ultimate ?: perks.firstOrNull { rows[it]?.kind == SkillKind.ULTIMATE }
            val ur = u?.let { rows[it] }
            if (u != null && ur != null) {
                nodes[u] = WheelNode(u, ur, -1, -1, -Math.PI / 2, 0.0, needs(u))
                drawOrder.add(u)
            }
            val opens = HashMap<String, ArrayList<String>>()
            for (id in drawOrder)
                for (n in nodes[id]?.needs ?: emptyList())
                    opens.getOrPut(n) { ArrayList() }.add(id)
            return SkillWheel(cls.id, skills, chances, nodes, drawOrder, opens,
                              2 * (outer + WheelGeometry.PERK_ICON / 2 + 8))
        }
    }
}

// ------------------------------------------------------------ a hero on the wheel

/** The hero the game had in view: its class, level, name, skills and perks. */
class WheelHero(val name: String?, val level: Int?, val heroClass: Any?,
                val skills: List<Pair<Any, Int>>, val perks: List<Any>) {
    companion object {
        fun of(o: JSONObject?): WheelHero? {
            o ?: return null
            val skills = o.optJSONArray("skills")?.let { a ->
                (0 until a.length()).mapNotNull { i ->
                    val s = a.optJSONObject(i) ?: return@mapNotNull null
                    val id = skillRef(s.opt("id")) ?: return@mapNotNull null
                    id to s.optInt("mastery")
                }
            } ?: emptyList()
            return WheelHero(o.strOrNull("name"), o.intOrNull("level"), skillRef(o.opt("class")), skills,
                             refs(o.optJSONArray("perks")))
        }

        fun refs(a: JSONArray?): List<Any> = a?.let { (0 until it.length()).mapNotNull { i -> skillRef(it.opt(i)) } } ?: emptyList()
    }
}

/**
 * What a hero has on its class's wheel: the skills learnt with their
 * mastery, the perks, what it could take next and what a level-up offers.
 * "Could take" reads the tables only: a skill below its last level; a perk
 * whose skill has a level to spare and whose needs are learnt; the ultimate
 * once its needs are.
 */
class HeroMarks(val shown: Boolean = false, val mastery: Map<String, Int> = emptyMap(),
                val perks: Set<String> = emptySet(), val open: Set<String> = emptySet(),
                val offer: Set<String> = emptySet()) {
    fun learnt(id: String) = mastery.containsKey(id) || id in perks

    companion object {
        val learntColor = Theme.gold
        val openColor = Color(0.55f, 0.86f, 0.42f)
        val offerColor = Color(0.48f, 0.80f, 1.0f)

        fun roman(n: Int) = listOf("", "I", "II", "III", "IV", "V")[n.coerceIn(0, 5)]

        fun make(wheel: SkillWheel, book: SkillBook, hero: WheelHero?, offer: List<Any>): HeroMarks {
            val cls = book.classID(hero?.heroClass)
            if (hero == null || (cls != null && cls != wheel.classID))
                return HeroMarks()
            val mastery = HashMap<String, Int>()
            val perks = HashSet<String>()
            for ((ref, m) in hero.skills) {
                if (m <= 0)
                    continue
                val id = book.id(ref) ?: continue
                val row = book.rows[id] ?: continue
                if (row.kind == SkillKind.SKILL) mastery[id] = m else perks.add(id)
            }
            hero.perks.mapNotNullTo(perks) { book.id(it) }
            val offered = offer.mapNotNull { book.id(it) }.toSet()
            val taken = HashMap<String, Int>()
            for (p in perks)
                book.rows[p]?.basic?.takeIf { it.isNotEmpty() }?.let { taken[it] = (taken[it] ?: 0) + 1 }
            fun learnt(id: String) = mastery.containsKey(id) || id in perks
            val open = HashSet<String>()
            for ((id, n) in wheel.nodes) {
                if (learnt(id) && n.ring != 0)
                    continue
                val needsMet = n.needs.all { learnt(it) }
                when (n.row.kind) {
                    SkillKind.SKILL -> mastery[id]?.let { if (it < n.row.masteries) open.add(id) }
                    SkillKind.ULTIMATE -> if (needsMet && n.needs.isNotEmpty()) open.add(id)
                    else -> {
                        val level = mastery[n.row.basic] ?: 0
                        if (needsMet && level > (taken[n.row.basic] ?: 0))
                            open.add(id)
                    }
                }
            }
            return HeroMarks(true, mastery, perks, open, offered)
        }
    }
}

/** The names, descriptions and pictures a wheel shows, read off the main thread once. */
class WheelTexts(val names: Map<String, String> = emptyMap(), val details: Map<String, List<LevelText>> = emptyMap(),
                 val icons: Map<String, ImageBitmap> = emptyMap()) {
    companion object {
        fun read(wheel: SkillWheel): WheelTexts {
            val names = HashMap<String, String>()
            val details = HashMap<String, List<LevelText>>()
            val icons = HashMap<String, ImageBitmap>()
            for ((id, n) in wheel.nodes) {
                names[id] = n.row.name()
                details[id] = n.row.details()
                // The learnt look, and a perk's greyed one (its first texture).
                for (ref in listOfNotNull(n.row.icon, n.row.textures.firstOrNull()))
                    if (ref.isNotEmpty() && ref !in icons)
                        GameArt.image(ref)?.let { icons[ref] = it }
            }
            return WheelTexts(names, details, icons)
        }
    }
}

// ------------------------------------------------------------------- the view

private object WheelMemory {
    /** The class shown last, for a wheel opened with no hero. */
    var lastClass: String? = null
}

@Composable
fun SkillWheelView(d: JSONObject) {
    val store = LocalStore.current
    val scope = rememberCoroutineScope()
    val hero = remember(d) { WheelHero.of(d.objOrNull("hero")) }
    val offer = remember(d) { WheelHero.refs(d.optJSONArray("offer")) }
    val openClass = d.strOrNull("class")
    val openSelect = d.strOrNull("select")
    var book by remember { mutableStateOf<SkillBook?>(null) }
    var loading by remember { mutableStateOf(true) }
    var classNames by remember { mutableStateOf(listOf<String>()) }
    var classIndex by remember { mutableStateOf(0) }
    var wheel by remember { mutableStateOf<SkillWheel?>(null) }
    var texts by remember { mutableStateOf(WheelTexts()) }
    var marks by remember { mutableStateOf(HeroMarks()) }
    var selected by remember { mutableStateOf<String?>(null) }
    var zoom by remember { mutableFloatStateOf(1f) }
    var pan by remember { mutableStateOf(Offset.Zero) }
    var picking by remember { mutableStateOf(false) }

    BackAction { store.send("wheel_close") }

    suspend fun show(i: Int) {
        val b = book ?: return
        val cls = b.classes.getOrNull(i) ?: return
        val made = withContext(Dispatchers.IO) {
            val w = SkillWheel.make(b, cls)
            w to WheelTexts.read(w)
        }
        classIndex = i
        WheelMemory.lastClass = cls.id
        selected = null
        wheel = made.first
        texts = made.second
        marks = HeroMarks.make(made.first, b, hero, offer)
        zoom = 1f
        pan = Offset.Zero
    }

    LaunchedEffect(Unit) {
        val b = withContext(Dispatchers.IO) { SkillBook.shared() }
        if (b == null || b.classes.isEmpty()) {
            loading = false
            return@LaunchedEffect
        }
        classNames = withContext(Dispatchers.IO) { b.classes.map { b.className(it) } }
        book = b
        val want = openClass ?: b.classID(hero?.heroClass) ?: WheelMemory.lastClass
        b.classes.indexOfFirst { it.id == want }.takeIf { it >= 0 }?.let { classIndex = it }
        show(classIndex)
        if (openSelect != null && wheel?.nodes?.containsKey(openSelect) == true)
            selected = openSelect
        loading = false
    }

    fun heroClassIndex(): Int {
        val b = book ?: return -1
        val c = b.classID(hero?.heroClass) ?: return -1
        return b.classes.indexOfFirst { it.id == c }
    }

    BoxWithConstraints(
        Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.55f))
            .pointerInput(Unit) { detectTapGestures { selected = null } },
        contentAlignment = Alignment.Center,
    ) {
        val phone = maxHeight < 500.dp
        val side = min((if (phone) 270 else 340).toFloat(), maxWidth.value * 0.38f).dp
        // The wheel is round: on a wide screen the panel keeps beside it, the two in the middle.
        Row(
            Modifier.widthIn(max = maxHeight + side + 40.dp).fillMaxHeight().padding(if (phone) 6.dp else 14.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            Box(Modifier.weight(1f).fillMaxHeight().clipToBounds(), contentAlignment = Alignment.Center) {
                val w = wheel
                when {
                    w != null -> WheelCanvas(w, texts, marks, selected, zoom, pan,
                                             { selected = it },
                                             { z, p -> zoom = z; pan = p })
                    loading -> Label("…", Theme.heading(28))
                    else -> Label(store.tr("В игре не нашлось таблицы навыков.", "The game has no skill table to show."),
                                  Theme.body(18), Modifier.panel())
                }
            }
            SidePanel(Modifier.width(side).fillMaxHeight(), phone, hero, marks, wheel, texts, selected,
                      classNames, classIndex, heroClassIndex(),
                      close = { store.send("wheel_close") },
                      pick = { selected = it },
                      openPicker = { picking = true },
                      showClass = { i -> scope.launch { show(i) } })
        }
    }

    if (picking) {
        val heroIndex = heroClassIndex()
        SheetPopup({ picking = false }) {
            GameSheet(store.tr("Колесо навыков", "Skill wheel"), 420.dp, { picking = false }) {
                Column(Modifier.heightIn(max = 460.dp).verticalScroll(rememberScrollState()),
                       verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    classNames.forEachIndexed { i, name ->
                        PlateButton(if (i == heroIndex) "$name ★" else name, Modifier.fillMaxWidth(),
                                    selected = i == classIndex) {
                            picking = false
                            scope.launch { show(i) }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun SidePanel(modifier: Modifier, phone: Boolean, hero: WheelHero?, marks: HeroMarks, wheel: SkillWheel?,
                      texts: WheelTexts, selected: String?, classNames: List<String>, classIndex: Int,
                      heroIndex: Int, close: () -> Unit, pick: (String) -> Unit, openPicker: () -> Unit,
                      showClass: (Int) -> Unit) {
    val store = LocalStore.current
    Column(modifier.panel(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            BackButton(close)
            Label(store.tr("Колесо навыков", "Skill wheel"), Theme.heading(if (phone) 20 else 24), lines = 1)
        }
        if (hero != null) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                Label(hero.name ?: store.tr("Герой", "Hero"), Theme.heading(if (phone) 16 else 18, Theme.text),
                      Modifier.weight(1f, fill = false), lines = 1)
                hero.level?.let {
                    Label(store.tr("уровень", "level") + " $it", Theme.body(if (phone) 13 else 14, Theme.textDim), lines = 1)
                }
                Spacer(Modifier.weight(1f))
                if (!marks.shown && heroIndex >= 0) {
                    // Another class's wheel: back to the hero's.
                    Label(store.tr("Его класс", "Their class"), Theme.body(13, Theme.gold, 700),
                          Modifier.clickable { showClass(heroIndex) }.padding(4.dp), lines = 1)
                }
            }
        }
        if (classNames.isNotEmpty()) {
            Row(Modifier.fillMaxWidth().heightIn(min = Theme.touch).gameField().clickable(onClick = openPicker)
                    .padding(horizontal = 12.dp),
                verticalAlignment = Alignment.CenterVertically) {
                Label(classNames[min(classIndex, classNames.size - 1)], Theme.heading(if (phone) 17 else 19, Theme.khakiText),
                      Modifier.weight(1f), lines = 1)
                Label("▾", Theme.heading(18, Theme.khakiText))
            }
        }
        Column(Modifier.weight(1f).fillMaxWidth().verticalScroll(rememberScrollState()),
               verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Details(phone, marks, wheel, texts, selected, pick)
        }
        if (marks.shown) {
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                LegendItem(HeroMarks.learntColor, store.tr("изучено", "learnt"))
                LegendItem(HeroMarks.openColor, store.tr("можно взять", "can take"))
                if (marks.offer.isNotEmpty())
                    LegendItem(HeroMarks.offerColor, store.tr("предлагают", "offered"))
            }
        }
    }
}

@Composable
private fun LegendItem(color: Color, label: String) {
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
        Canvas(Modifier.size(14.dp)) {
            val w = 2.5.dp.toPx()
            drawCircle(color, radius = size.minDimension / 2 - w / 2, style = Stroke(w))
        }
        Label(label, Theme.body(12, Theme.textDim), lines = 1)
    }
}

@Composable
private fun Details(phone: Boolean, marks: HeroMarks, wheel: SkillWheel?, texts: WheelTexts, selected: String?,
                    pick: (String) -> Unit) {
    val store = LocalStore.current
    val node = selected?.let { wheel?.nodes?.get(it) }
    if (wheel == null)
        return
    if (node == null) {
        Label(store.tr("Нажмите на навык или способность: здесь появится, что она даёт и что для неё нужно. Щипок или двойное касание — увеличить.",
                       "Tap a skill or a perk to see what it does and what it needs. Pinch or double-tap to zoom."),
              Theme.body(if (phone) 14 else 15, Theme.textDim))
        return
    }
    val id = node.id
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        GameImage(node.row.icon, Modifier.size(48.dp))
        Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Label(texts.names[id] ?: "", Theme.heading(if (phone) 18 else 20))
            Label(kindLine(store, node, wheel, texts), Theme.body(14, Theme.textDim))
            heroState(store, marks, node)?.let { (s, c) -> Label(s, Theme.body(14, c, 700)) }
        }
    }
    val current = marks.mastery[id]?.let { node.row.slot(it) }
    for (t in texts.details[id] ?: emptyList()) {
        if (t.title.isNotEmpty())
            Label(if (t.level == current) "${t.title} ✓" else t.title,
                  Theme.body(15, if (t.level == current) HeroMarks.learntColor else Theme.khakiText, 700))
        Label(t.text, Theme.body(if (phone) 14 else 15))
    }
    Links(store.tr("Требует", "Needs"), node.needs, wheel, texts, pick)
    Links(store.tr("Открывает", "Opens"), wheel.opens[id] ?: emptyList(), wheel, texts, pick)
    if (node.ring == 0)
        Links(store.tr("Способности", "Perks"),
              wheel.drawOrder.filter { (wheel.nodes[it]?.ring ?: 0) > 0 && wheel.nodes[it]?.row?.basic == id },
              wheel, texts, pick)
}

/** The hero's side of a node, when a hero is on the wheel. */
private fun heroState(store: ScreenStore, marks: HeroMarks, n: WheelNode): Pair<String, Color>? {
    if (!marks.shown)
        return null
    if (n.id in marks.offer)
        return store.tr("Предлагают сейчас", "Offered now") to HeroMarks.offerColor
    marks.mastery[n.id]?.let {
        return store.tr("Изучено", "Learnt") + ": ${HeroMarks.roman(it)} / ${HeroMarks.roman(n.row.masteries)}" to
            HeroMarks.learntColor
    }
    if (n.id in marks.perks)
        return store.tr("Изучено", "Learnt") to HeroMarks.learntColor
    if (n.id in marks.open)
        return store.tr("Можно взять", "Can take") to HeroMarks.openColor
    return store.tr("Не изучено", "Not learnt") to Theme.textDim
}

private fun kindLine(store: ScreenStore, n: WheelNode, w: SkillWheel, texts: WheelTexts): String = when (n.row.kind) {
    SkillKind.SKILL -> {
        var s = if (n.row.owner == w.classID) store.tr("Расовый навык", "Racial skill") else store.tr("Навык", "Skill")
        w.chances[n.id]?.let { s += " · " + store.tr("шанс", "chance") + " $it%" }
        s
    }
    SkillKind.ULTIMATE -> store.tr("Высшая способность", "Ultimate")
    else -> texts.names[n.row.basic]?.takeIf { it.isNotEmpty() } ?: store.tr("Способность", "Perk")
}

@Composable
private fun Links(title: String, ids: List<String>, w: SkillWheel, texts: WheelTexts, pick: (String) -> Unit) {
    if (ids.isEmpty())
        return
    Label(title, Theme.body(15, Theme.khakiText, 700), Modifier.padding(top = 4.dp))
    for (other in ids) {
        Row(Modifier.fillMaxWidth().heightIn(min = 36.dp)
                .clickable(remember { MutableInteractionSource() }, null) { pick(other) },
            verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            GameImage(w.nodes[other]?.row?.icon, Modifier.size(30.dp))
            Label(texts.names[other] ?: other, Theme.body(15), Modifier.weight(1f))
        }
    }
}

/**
 * The wheel itself: the backdrop, lines for the chosen node's chain, the
 * icons, drawn at `zoom` x the size that fits, moved by `pan`. A tap picks the
 * icon under it (or clears), a double tap zooms in or back, a pinch zooms and
 * a drag pans once zoomed.
 */
@Composable
private fun WheelCanvas(wheel: SkillWheel, texts: WheelTexts, marks: HeroMarks, selected: String?, zoom: Float,
                        pan: Offset, select: (String?) -> Unit, move: (Float, Offset) -> Unit) {
    val measurer = rememberTextMeasurer()
    // The gestures read the latest values through these.
    val now = remember { arrayOf<Any?>(null, null, null, null) }
    now[0] = zoom
    now[1] = pan
    now[2] = selected
    var area by remember { mutableStateOf(IntSize.Zero) }

    /** The scale (pixels a wheel unit) and the wheel's top left on the canvas. */
    fun frame(z: Float, p: Offset, size: IntSize): Pair<Float, Offset> {
        val fit = min(size.width, size.height) / wheel.size.toFloat()
        val s = fit * z
        val half = wheel.size.toFloat() / 2 * s
        return s to Offset(size.width / 2f + p.x - half, size.height / 2f + p.y - half)
    }

    fun hit(at: Offset): String? {
        val (s, o) = frame(now[0] as Float, now[1] as Offset, area)
        for (id in wheel.drawOrder.asReversed()) {
            val n = wheel.nodes[id] ?: continue
            val r = iconSize(n) / 2 * s
            if (hypot(at.x - (o.x + wheel.x(n).toFloat() * s), at.y - (o.y + wheel.y(n).toFloat() * s)) <= r + 4f)
                return id
        }
        return null
    }

    Canvas(
        Modifier.fillMaxSize()
            .pointerInput(wheel) {
                detectTapGestures(
                    onDoubleTap = {
                        if ((now[0] as Float) > 1.05f) move(1f, Offset.Zero) else move(2.2f, now[1] as Offset)
                    },
                    onTap = { at ->
                        val id = hit(at)
                        select(if (id != null && id != now[2]) id else null)
                    },
                )
            }
            .pointerInput(wheel) {
                detectTransformGestures { _, change, factor, _ ->
                    val z = ((now[0] as Float) * factor).coerceIn(1f, 4f)
                    val p = if (z > 1.01f) (now[1] as Offset) + change else Offset.Zero
                    now[0] = z
                    now[1] = p
                    move(z, p)
                }
            },
    ) {
        area = IntSize(size.width.toInt(), size.height.toInt())
        val (s, o) = frame(zoom, pan, area)
        fun at(ux: Double, uy: Double) = Offset(o.x + ux.toFloat() * s, o.y + uy.toFloat() * s)
        val c = (wheel.size / 2)
        val centre = at(c, c)
        val geo = WheelGeometry(wheel.skills.size)

        // The backdrop: the disc, its rim, the skills' and the perks' rings, the slices.
        drawCircle(Theme.panel.copy(alpha = 0.92f), radius = (c * s).toFloat(), center = centre)
        drawCircle(Theme.goldDim, radius = ((c - 2) * s).toFloat(), center = centre, style = Stroke(3 * s))
        for (r in listOf(geo.skillRadius, geo.firstRow - WheelGeometry.PERK_ICON / 2 - 8))
            drawCircle(Theme.goldDim.copy(alpha = 0.5f), radius = (r * s).toFloat(), center = centre, style = Stroke(1 * s))
        for (i in wheel.skills.indices) {
            val a = geo.center(i) + geo.width / 2
            drawLine(Theme.goldDim.copy(alpha = 0.35f), at(c + 110 * cos(a), c + 110 * sin(a)),
                     at(c + (c - 6) * cos(a), c + (c - 6) * sin(a)), 1 * s)
        }
        drawCircle(Theme.goldDim.copy(alpha = 0.6f), radius = 100 * s, center = centre, style = Stroke(1.5f * s))

        // The chosen node's chain: what it needs, what it opens, and a perk's skill.
        val chain = selected?.let { wheel.chain(it) } ?: emptySet()
        val opens = selected?.let { wheel.opens[it] }?.toSet() ?: emptySet()
        val lit = chain + opens + listOfNotNull(selected)
        if (selected != null) {
            for (id in lit) {
                val n = wheel.nodes[id] ?: continue
                for (need in n.needs) {
                    if (need !in lit)
                        continue
                    val m = wheel.nodes[need] ?: continue
                    drawLine(Theme.gold, at(wheel.x(m), wheel.y(m)), at(wheel.x(n), wheel.y(n)), 3 * s, StrokeCap.Round)
                }
            }
            val n = wheel.nodes[selected]
            val skill = n?.let { wheel.nodes[it.row.basic] }
            if (n != null && n.ring > 0 && skill != null)
                drawLine(Theme.accent.copy(alpha = 0.7f), at(wheel.x(skill), wheel.y(skill)), at(wheel.x(n), wheel.y(n)),
                         2 * s, StrokeCap.Round, PathEffect.dashPathEffect(floatArrayOf(5 * s, 5 * s)))
        }

        for (id in wheel.drawOrder) {
            val n = wheel.nodes[id] ?: continue
            val dim = selected != null && id !in lit && n.ring != 0
            drawNode(wheel, texts, marks, n, selected == id, dim, at(wheel.x(n), wheel.y(n)), s, measurer)
        }
    }
}

private fun iconSize(n: WheelNode) = when {
    n.ring == 0 -> WheelGeometry.SKILL_ICON
    n.ring < 0 -> WheelGeometry.ULTIMATE_ICON
    else -> WheelGeometry.PERK_ICON
}

/** A node: its round picture, its ring (chosen, offered, learnt, could take, plain) and a skill's badges. */
private fun DrawScope.drawNode(wheel: SkillWheel, texts: WheelTexts, marks: HeroMarks, n: WheelNode, chosen: Boolean,
                               dim: Boolean, p: Offset, s: Float, measurer: TextMeasurer) {
    val r = (iconSize(n) / 2).toFloat() * s
    val (color, width) = when {
        chosen -> Theme.gold to 3.5f
        n.id in marks.offer -> HeroMarks.offerColor to 3.5f
        marks.learnt(n.id) -> HeroMarks.learntColor to 2.5f
        n.id in marks.open -> HeroMarks.openColor to 2.5f
        else -> (if (n.row.kind == SkillKind.ULTIMATE) Theme.accent else Color.Black.copy(alpha = 0.6f)) to 1.5f
    }
    // A hero's perk not learnt: the game's own greyed picture of it, unless
    // the hero could take it now.
    val unlearnt = marks.shown && !marks.learnt(n.id)
    val grey = unlearnt && n.ring != 0 && n.id !in marks.open && n.id !in marks.offer
    val ref = if (grey && n.row.textures.size > 1 && n.row.textures[0].isNotEmpty()) n.row.textures[0] else n.row.icon
    val alpha = when {
        dim -> 0.35f
        unlearnt && n.ring == 0 && n.id !in marks.open -> 0.6f
        else -> 1f
    }
    if (n.id in marks.offer)
        for (k in 3 downTo 1)
            drawCircle(HeroMarks.offerColor.copy(alpha = 0.18f * alpha), radius = r + 2f * k * s, center = p)
    val circle = Path().apply { addOval(androidx.compose.ui.geometry.Rect(p, r)) }
    val image = ref?.let { texts.icons[it] }
    clipPath(circle) {
        drawCircle(Theme.well, radius = r, center = p, alpha = alpha)
        if (image != null) {
            // Filled: the picture's middle square over the circle.
            val side = min(image.width, image.height)
            drawImage(image, IntOffset((image.width - side) / 2, (image.height - side) / 2), IntSize(side, side),
                      IntOffset((p.x - r).toInt(), (p.y - r).toInt()), IntSize((2 * r).toInt(), (2 * r).toInt()),
                      alpha = alpha)
        }
    }
    val w = width * s
    drawCircle(color.copy(alpha = color.alpha * alpha), radius = r - w / 2, center = p, style = Stroke(w))

    if (n.ring != 0)
        return
    val k = s / (density * fontScale)
    marks.mastery[n.id]?.let { m ->
        badge(measurer, HeroMarks.roman(m), TextStyle(fontSize = (12 * k).sp, fontWeight = FontWeight.Black,
                                                       fontFamily = FontFamily.Serif, color = Theme.gold),
              Offset(p.x, p.y - r - 8 * s + 7 * s), 0.75f, s, capsule = true)
    }
    wheel.chances[n.id]?.let { c ->
        badge(measurer, "$c%", TextStyle(fontSize = (13 * k).sp, fontWeight = FontWeight.Bold, color = Theme.gold),
              Offset(p.x, p.y + r + 9 * s - 7 * s), 0.7f, s, capsule = false)
    }
}

/** A small label centred on `centre` on a dark plate (a capsule, or a rounded box). */
private fun DrawScope.badge(measurer: TextMeasurer, text: String, style: TextStyle, centre: Offset, shade: Float,
                            s: Float, capsule: Boolean) {
    val layout = measurer.measure(text, style)
    val pad = (if (capsule) 4 else 3) * s
    val w = layout.size.width + 2 * pad
    val h = layout.size.height.toFloat()
    val topLeft = Offset(centre.x - w / 2, centre.y - h / 2)
    drawRoundRect(Color.Black.copy(alpha = shade), topLeft, Size(w, h),
                  CornerRadius(if (capsule) h / 2 else 3 * s))
    drawText(layout, topLeft = Offset(topLeft.x + pad, topLeft.y))
}
