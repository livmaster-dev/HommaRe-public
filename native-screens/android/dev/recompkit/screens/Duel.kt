// Duel.kt - "duel" and "duel3" (and their LAN kinds): two players choose, one
// after the other, from the game's ready heroes, one each in a duel, three
// each in a 3x3; the settings (arena, speed or dynamic battles) are the first
// player's. As Duel.swift has them; the presets come from the game's own table.
package dev.recompkit.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import org.json.JSONObject

/** One of the game's ready heroes (UI/MPDMLobby/presets.(DuelPresets).xdb). */
data class DuelPreset(val id: Int, val name: String, val left: String, val right: String, val round: String) {
    companion object {
        val all: List<DuelPreset> by lazy { load() }

        private fun load(): List<DuelPreset> {
            val xml = GameArt.file("UI/MPDMLobby/presets.(DuelPresets).xdb")?.toString(Charsets.UTF_8) ?: return emptyList()
            fun attr(item: String, tag: String): String {
                val at = item.indexOf("<$tag href=\"")
                if (at < 0) return ""
                val start = at + tag.length + 8
                val end = item.indexOf('"', start)
                return if (end > start) item.substring(start, end) else ""
            }
            return xml.split("<Item>").drop(1).mapIndexed { i, item ->
                DuelPreset(i, GameArt.text(attr(item, "PresetNameFileRef")) ?: "#${i + 1}",
                           attr(item, "LeftFace"), attr(item, "RightFace"), attr(item, "RoundedFace"))
            }
        }
    }
}

@Composable
fun DuelView(doc: JSONObject) {
    val store = LocalStore.current
    val screen = doc.str("screen")
    val triple = screen == "duel3" || screen == "lan_duel3"
    val turn = doc.optInt("turn")
    val presets = remember(doc.optInt("count")) { DuelPreset.all.take(doc.optInt("count")) }
    val players = doc.objects("players")
    val names = doc.strings("player_names") ?: emptyList()
    val random = doc.str("random")
    val buttons = doc.buttons()
    val chat = doc.objOrNull("chat")
    var slot by remember { mutableStateOf(0) }
    var chatting by remember { mutableStateOf(false) }
    LaunchedEffect(turn) { slot = 0 }
    val current = players.getOrNull(turn)
    val currentPicks = current?.optJSONArray("picks")?.let { a -> (0 until a.length()).map { a.optInt(it) } } ?: emptyList()
    fun pickName(i: Int) = if (i == -1) random else presets.getOrNull(i)?.name ?: "—"

    Column(Modifier.fillMaxSize().padding(start = 8.dp, end = 8.dp, top = 6.dp, bottom = 4.dp),
           verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.weight(1f)) { ScreenHeader(doc.str("title")) { store.send("back") } }
            if (chat != null)
                PlateButton(store.tr("Чат", "Chat")) { chatting = true }
        }
        Row(Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Column(Modifier.width(290.dp).verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Column(Modifier.fillMaxWidth().panel().padding(2.dp), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                    for (k in 0 until minOf(2, players.size)) {
                        val p = players[k]
                        val active = k == turn
                        val picks = p.optJSONArray("picks")?.let { a -> (0 until a.length()).map { a.optInt(it) } } ?: emptyList()
                        Column(Modifier.fillMaxWidth().alpha(if (p.optBoolean("shown") || active) 1f else 0.6f)
                                   .background(if (active) Theme.rowSelected else Color.Transparent, RoundedCornerShape(8.dp))
                                   .padding(horizontal = 6.dp, vertical = 4.dp)) {
                            Label(names.getOrNull(k) ?: "", Theme.heading(16, if (active) Theme.gold else Theme.textDim))
                            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                                picks.forEachIndexed { s, pick ->
                                    Row(Modifier.then(if (!triple) Modifier.weight(1f) else Modifier)
                                            .border(1.5.dp, if (active && triple && s == slot) Theme.gold else Color.Transparent,
                                                    RoundedCornerShape(8.dp))
                                            .clickable { if (active) slot = s }.padding(3.dp),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                                        val preset = presets.getOrNull(pick)
                                        Box(Modifier.size(40.dp).background(Theme.well, RoundedCornerShape(6.dp)),
                                            contentAlignment = Alignment.Center) {
                                            if (preset != null) GameImage(preset.round, Modifier.fillMaxSize())
                                            else Label(if (pick == -1) "?" else "", Theme.heading(20))
                                        }
                                        if (!triple)
                                            Label(pickName(pick), Theme.body(15, weight = 500), lines = 2)
                                    }
                                }
                            }
                        }
                    }
                }
                val enabled = doc.optBoolean("settings_enabled", true)
                Column(Modifier.fillMaxWidth().alpha(if (enabled) 1f else 0.5f).panel().padding(horizontal = 6.dp),
                       verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    DuelChoice(doc.str("arena_label"), doc.strings("arenas") ?: emptyList(), doc.optInt("arena"), enabled) {
                        store.send("arena", mapOf("index" to it))
                    }
                    val speeds = doc.strings("speeds")
                    val speed = doc.intOrNull("speed")
                    if (speeds != null && speed != null)
                        DuelChoice(doc.str("speed_label"), speeds, speed, enabled) { store.send("speed", mapOf("index" to it)) }
                    doc.objOrNull("dynamic")?.let { d ->
                        SwitchRow(d.str("label"), d.optBoolean("on"), enabled = enabled) {
                            store.send("dynamic", mapOf("value" to if (it) 1 else 0))
                        }
                    }
                }
            }
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                val picked = currentPicks.getOrNull(if (triple) slot else 0) ?: -2
                val taken = currentPicks.filterIndexed { i, v -> i != slot && v >= 0 }.toSet()
                LazyVerticalGrid(GridCells.Fixed(5), Modifier.weight(1f).fillMaxWidth().panel(),
                                 contentPadding = androidx.compose.foundation.layout.PaddingValues(8.dp),
                                 horizontalArrangement = Arrangement.spacedBy(6.dp),
                                 verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    item {
                        PresetCell(random, picked == -1, false, { Label("?", Theme.heading(30)) }) {
                            store.send("pick", if (triple) mapOf("index" to -1, "slot" to slot) else mapOf("index" to -1))
                        }
                    }
                    items(presets) { p ->
                        PresetCell(p.name, picked == p.id, triple && p.id in taken, { GameImage(p.round, Modifier.fillMaxSize()) }) {
                            store.send("pick", if (triple) mapOf("index" to p.id, "slot" to slot) else mapOf("index" to p.id))
                        }
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    buttons.named("back")?.let { b -> PlateButton(b.label, Modifier.widthIn(max = 170.dp)) { store.send("back") } }
                    buttons.named("next")?.let { b ->
                        PrimaryButton(b.label, Modifier.weight(1f), enabled = b.enabled) { store.send("next") }
                    }
                }
            }
        }
    }
    if (chatting && chat != null)
        SheetPopup({ chatting = false }, focusable = true) {
            GameSheet(store.tr("Чат", "Chat"), 600.dp, { chatting = false }) {
                ChatPanel(chat, Modifier.height(260.dp))
            }
        }
}

@Composable
private fun DuelChoice(label: String, values: List<String>, index: Int, enabled: Boolean, pick: (Int) -> Unit) {
    Row(Modifier.fillMaxWidth().heightIn(min = Theme.touch), verticalAlignment = Alignment.CenterVertically) {
        Label(label, Theme.body(14, Theme.textDim), Modifier.weight(1f), lines = 1)
        DropField(label, values, index, enabled = enabled, minWidth = 100.dp, pick = pick)
    }
}

@Composable
private fun PresetCell(title: String, picked: Boolean, taken: Boolean, icon: @Composable () -> Unit, tap: () -> Unit) {
    Column(
        Modifier.fillMaxWidth().heightIn(min = 80.dp).alpha(if (taken) 0.35f else 1f)
            .background(if (picked) Theme.rowSelected else Theme.row, RoundedCornerShape(8.dp))
            .border(1.5.dp, if (picked) Theme.gold else Color.Transparent, RoundedCornerShape(8.dp))
            .clickable(!taken, onClick = tap).padding(4.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(3.dp),
    ) {
        Box(Modifier.height(44.dp).fillMaxWidth(), contentAlignment = Alignment.Center) { icon() }
        Label(title, Theme.body(12, if (picked) Theme.gold else Theme.text, 500), lines = 2, align = TextAlign.Center)
    }
}
