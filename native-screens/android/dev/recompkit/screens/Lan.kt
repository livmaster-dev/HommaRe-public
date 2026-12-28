// Lan.kt - the LAN games' screens, as Lan.swift has them: the server list
// ("lan_lobby", the standard and the duel lobby alike, ubi.com's too), a
// settings form ("form": the duel's "create a game", the ubi-gs login), a list
// to pick a row from ("table": the ubi-gs channels) and the chat both lobbies
// and the players screens carry. The game keeps everything; the views show it
// and send the screen's own commands.
package dev.recompkit.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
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
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import org.json.JSONObject

/** A list row of the lobbies and lists: its first cell large, the others small beneath, labelled. */
@Composable
fun ListRow(title: String, detail: String, selected: Boolean, tap: () -> Unit, prefix: String = "",
            badge: String? = null) {
    Column(
        Modifier.fillMaxWidth().heightIn(min = 52.dp)
            .background(if (selected) Theme.rowSelected else Theme.row, RoundedCornerShape(8.dp))
            .border(1.5.dp, if (selected) Theme.gold else Color.Transparent, RoundedCornerShape(8.dp))
            .clickable(onClick = tap).padding(horizontal = 12.dp, vertical = 8.dp),
        verticalArrangement = Arrangement.spacedBy(3.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            if (prefix.isNotEmpty()) Label(prefix, Theme.body(13, Theme.goldDim))
            Label(title, Theme.heading(19, if (selected) Theme.gold else Theme.text), Modifier.weight(1f, fill = false),
                  lines = 1)
            if (badge != null)
                Label(badge, Theme.body(12, Theme.accentText, 500),
                      Modifier.background(Theme.goldDim, RoundedCornerShape(50)).padding(horizontal = 6.dp))
        }
        if (detail.isNotEmpty())
            Label(detail, Theme.body(13, Theme.textDim), lines = 1)
    }
}

/** The other cells of a row, each with its column's name. */
fun labelled(cells: List<String>, columns: List<String>): String =
    cells.drop(1).mapIndexedNotNull { i, v -> if (v.isEmpty()) null else "${columns.getOrNull(i + 1) ?: ""}: $v" }
        .joinToString("  ·  ")

/** Two tabs as the segmented control iOS has. */
@Composable
fun Segments(names: List<String>, chosen: Int, choose: (Int) -> Unit) {
    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        names.forEachIndexed { i, n -> PlateButton(n, Modifier.weight(1f), selected = i == chosen) { choose(i) } }
    }
}

/** The chat log the game keeps, newest at the bottom, and a line to type into. */
@Composable
fun ChatPanel(chat: JSONObject, modifier: Modifier = Modifier, compact: Boolean = false) {
    val store = LocalStore.current
    val lines = chat.strings("lines") ?: emptyList()
    var draft by remember { mutableStateOf("") }
    val list = rememberLazyListState()
    LaunchedEffect(lines.size) { if (lines.isNotEmpty()) list.scrollToItem(lines.size - 1) }
    val send = {
        val line = draft.trim()
        if (line.isNotEmpty()) {
            store.send("chat", mapOf("text" to line))
            draft = ""
        }
    }
    Column(modifier, verticalArrangement = Arrangement.spacedBy(6.dp)) {
        LazyColumn(Modifier.weight(1f).fillMaxWidth().background(Theme.well, RoundedCornerShape(8.dp)), list,
                   contentPadding = androidx.compose.foundation.layout.PaddingValues(8.dp),
                   verticalArrangement = Arrangement.spacedBy(3.dp)) {
            itemsIndexed(lines) { _, line -> Label(line, Theme.body(if (compact) 13 else 14)) }
        }
        if (chat.optBoolean("enabled")) {
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.weight(1f)) {
                    BasicTextField(draft, { draft = it },
                                   Modifier.fillMaxWidth().heightIn(min = 40.dp).gameField()
                                       .padding(horizontal = 10.dp, vertical = 9.dp),
                                   textStyle = Theme.body(15), singleLine = true, cursorBrush = SolidColor(Theme.gold),
                                   keyboardOptions = KeyboardOptions(imeAction = ImeAction.Send),
                                   keyboardActions = KeyboardActions(onSend = { send() }))
                    if (draft.isEmpty())
                        Label(chat.strOrNull("hint") ?: store.tr("Сообщение", "Message"), Theme.body(15, Theme.textDim),
                              Modifier.padding(horizontal = 10.dp, vertical = 9.dp))
                }
                PlateButton(store.tr("Отправить", "Send"), enabled = draft.isNotBlank()) { send() }
            }
        }
    }
}

/** The game at work (joining, creating): its words over everything, no touch through. */
@Composable
fun BusyOverlay(text: String, cancel: String? = null, onCancel: () -> Unit = {}) {
    Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.45f))
            .clickable(remember { MutableInteractionSource() }, null) {},
        contentAlignment = Alignment.Center) {
        Column(Modifier.panel().padding(14.dp), horizontalAlignment = Alignment.CenterHorizontally,
               verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Label("…", Theme.heading(28))
            Label(text, Theme.heading(22), align = TextAlign.Center)
            if (cancel != null)
                PlateButton(cancel, Modifier.width(180.dp), onClick = onCancel)
        }
    }
}

@Composable
fun LanLobbyView(doc: JSONObject) {
    val store = LocalStore.current
    val columns = doc.strings("columns") ?: emptyList()
    val games = doc.objects("games")
    val gameSelected = doc.optInt("selected", -1)
    var pending by remember { mutableStateOf<Int?>(null) }
    LaunchedEffect(gameSelected) { pending = null }
    val selected = pending ?: gameSelected
    var tab by remember { mutableStateOf(0) }
    val chat = doc.objOrNull("chat")
    val players = doc.strings("players") ?: emptyList()
    val picked = doc.intOrNull("player_selected")
    val buttons = doc.buttons()
    Column(Modifier.fillMaxSize().padding(start = 8.dp, end = 8.dp, top = 6.dp, bottom = 4.dp),
           verticalArrangement = Arrangement.spacedBy(8.dp)) {
        ScreenHeader(doc.str("title")) { store.send("press", mapOf("name" to "back")) }
        BoxWithConstraints(Modifier.weight(1f)) {
            val w = maxWidth * 0.6f
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Column(Modifier.width(w).fillMaxHeight().panel().padding(8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    LazyColumn(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        if (games.isEmpty())
                            item {
                                Label(doc.strOrNull("empty") ?: store.tr("Ищем игры в этой сети…",
                                                                         "Looking for games on this network…"),
                                      Theme.body(15, Theme.textDim), Modifier.fillMaxWidth().padding(40.dp),
                                      align = TextAlign.Center)
                            }
                        itemsIndexed(games) { i, g ->
                            val cells = g.strings("cells") ?: emptyList()
                            ListRow(cells.firstOrNull() ?: "", labelled(cells, columns), i == selected, {
                                if (i != selected) {
                                    pending = i
                                    store.send("select", mapOf("index" to i))
                                }
                            }, prefix = if (g.optBoolean("locked")) "🔒" else "",
                                badge = if (g.optBoolean("started")) store.tr("идёт", "started") else null)
                        }
                    }
                    for (f in doc.objects("filters"))
                        SwitchRow(f.str("label"), f.optBoolean("on"), 14) { store.send("filter", mapOf("id" to f.optInt("id"))) }
                }
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Column(Modifier.weight(1f).fillMaxWidth().panel().padding(8.dp),
                           verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        if (chat != null)
                            Segments(listOf(doc.strOrNull("players_title") ?: store.tr("Игроки", "Players"),
                                            store.tr("Чат", "Chat")), tab) { tab = it }
                        if (tab == 1 && chat != null) {
                            ChatPanel(chat, Modifier.weight(1f), compact = true)
                        } else {
                            Column(Modifier.weight(1f).fillMaxWidth().background(Theme.well, RoundedCornerShape(8.dp))
                                       .verticalScroll(rememberScrollState()).padding(8.dp),
                                   verticalArrangement = Arrangement.spacedBy(4.dp)) {
                                players.forEachIndexed { i, p ->
                                    val on = picked != null && i == picked
                                    Label("• $p", Theme.body(15, if (on) Theme.gold else Theme.text),
                                          Modifier.fillMaxWidth().heightIn(min = 32.dp)
                                              .background(if (on) Theme.rowSelected else Color.Transparent,
                                                          RoundedCornerShape(6.dp))
                                              .then(if (picked != null) Modifier.clickable {
                                                  if (i != picked) store.send("select_player", mapOf("index" to i))
                                              } else Modifier).padding(horizontal = 6.dp, vertical = 6.dp))
                                }
                            }
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        for (b in buttons.filter { it.name != "join" && it.name != "back" })
                            PlateButton(b.label, Modifier.weight(1f), enabled = b.enabled) {
                                store.send("press", mapOf("name" to b.name))
                            }
                    }
                    buttons.named("join")?.let { b ->
                        PrimaryButton(b.label, Modifier.fillMaxWidth(), enabled = b.enabled && selected >= 0) {
                            store.send("press", mapOf("name" to "join"))
                        }
                    }
                }
            }
        }
    }
    doc.strOrNull("busy")?.let { BusyOverlay(it) }
}

/** A dialog in the middle: the title, its rows, its buttons; the game's wait box over it while busy. */
@Composable
private fun Dialog(doc: JSONObject, width: androidx.compose.ui.unit.Dp, rows: @Composable ColumnScope.() -> Unit) {
    val store = LocalStore.current
    val buttons = doc.buttons()
    val main = if (buttons.named("ok") != null) "ok" else "join"
    Box(Modifier.fillMaxSize().padding(vertical = 8.dp), contentAlignment = Alignment.Center) {
        Column(Modifier.width(width).panel().padding(4.dp), verticalArrangement = Arrangement.spacedBy(10.dp),
               horizontalAlignment = Alignment.CenterHorizontally) {
            Label(doc.str("title"), Theme.heading(24))
            Column(Modifier.weight(1f, fill = false).verticalScroll(rememberScrollState()),
                   verticalArrangement = Arrangement.spacedBy(6.dp), content = rows)
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                for (b in buttons.filter { it.name != main })
                    PlateButton(b.label, Modifier.weight(1f), enabled = b.enabled) {
                        store.send("press", mapOf("name" to b.name))
                    }
                buttons.named(main)?.let { b ->
                    PrimaryButton(b.label, Modifier.weight(1f), enabled = b.enabled) {
                        store.send("press", mapOf("name" to main))
                    }
                }
            }
        }
    }
    doc.strOrNull("busy")?.let { busy ->
        BusyOverlay(busy, doc.strOrNull("busy_cancel")) { store.send("press", mapOf("name" to "busy_cancel")) }
    }
}

@Composable
fun FormView(doc: JSONObject) {
    Dialog(doc, 480.dp) {
        for (f in doc.objects("fields"))
            FormFieldRow(f)
        doc.strOrNull("note")?.let { Label(it, Theme.body(13, Theme.textDim), Modifier.padding(top = 2.dp)) }
    }
}

@Composable
fun TableView(doc: JSONObject) {
    val store = LocalStore.current
    val columns = doc.strings("columns") ?: emptyList()
    val rows = doc.optJSONArray("rows")
    val gameSelected = doc.optInt("selected", -1)
    var pending by remember { mutableStateOf<Int?>(null) }
    LaunchedEffect(gameSelected) { pending = null }
    val selected = pending ?: gameSelected
    Dialog(doc, 520.dp) {
        val n = rows?.length() ?: 0
        if (n == 0)
            Label("…", Theme.heading(28), Modifier.fillMaxWidth().padding(30.dp), align = TextAlign.Center)
        for (i in 0 until n) {
            val cells = rows!!.optJSONArray(i)?.strings() ?: emptyList()
            ListRow(cells.firstOrNull() ?: "", labelled(cells, columns), i == selected, {
                if (i != selected) {
                    pending = i
                    store.send("select", mapOf("index" to i))
                }
            })
        }
    }
}

/** One setting of a form; a text is sent as it is typed. */
@Composable
fun FormFieldRow(field: JSONObject) {
    val store = LocalStore.current
    val id = field.optInt("id")
    val enabled = field.optBoolean("enabled", true)
    Box(Modifier.fillMaxWidth().alpha(if (enabled) 1f else 0.45f)) {
        when (field.str("kind")) {
            "toggle" -> SwitchRow(field.str("label"), field.optBoolean("on"), enabled = enabled) {
                store.send("set", mapOf("id" to id, "value" to if (it) 1 else 0))
            }
            "choice" -> Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Label(field.str("label"), Theme.body(16), Modifier.weight(1f), lines = 1)
                DropField(field.str("label"), field.strings("values") ?: emptyList(), field.intOrNull("index") ?: -1,
                          enabled = enabled) { store.send("set", mapOf("id" to id, "value" to it)) }
            }
            else -> {
                var draft by remember(field.str("text")) { mutableStateOf(field.str("text")) }
                val allowed = field.strOrNull("allowed")
                Column(verticalArrangement = Arrangement.spacedBy(3.dp)) {
                    Label(field.str("label"), Theme.body(13, Theme.textDim))
                    BasicTextField(
                        draft,
                        { typed ->
                            val t = if (allowed != null) typed.filter { it in allowed } else typed
                            draft = t
                            if (t != field.str("text"))
                                store.send("text", mapOf("id" to id, "text" to t), feedback = false)
                        },
                        Modifier.fillMaxWidth().heightIn(min = Theme.touch).gameField()
                            .padding(horizontal = 10.dp, vertical = 11.dp),
                        enabled = enabled,
                        textStyle = Theme.body(17), singleLine = true, cursorBrush = SolidColor(Theme.gold),
                        visualTransformation = if (field.str("kind") == "secret") PasswordVisualTransformation()
                                               else VisualTransformation.None,
                        keyboardOptions = KeyboardOptions(autoCorrectEnabled = false),
                    )
                }
            }
        }
    }
}
