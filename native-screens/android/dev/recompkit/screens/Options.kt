// Options.kt - "options": the game's options, a tab per category, with the
// category's rows as the game built them (headers, switches, choices); and
// "hall_of_fame": the best games, by campaign or by scenario. As Options.swift
// and HallOfFame.swift have them.
package dev.recompkit.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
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
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import org.json.JSONObject

/** A choice of many values: the game's ComboBox, its list as a sheet. */
@Composable
fun DropField(title: String, values: List<String>, index: Int, modifier: Modifier = Modifier,
              enabled: Boolean = true, minWidth: Dp = 140.dp, pick: (Int) -> Unit) {
    var open by remember { mutableStateOf(false) }
    Row(
        modifier.widthIn(min = minWidth).heightIn(min = Theme.touch).gameField()
            .clickable(enabled && values.isNotEmpty()) { open = true }.padding(horizontal = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        Label(values.getOrNull(index) ?: "—", Theme.body(16, weight = 500), Modifier.weight(1f, fill = false), lines = 1)
        GameImage(Kit.dropIcon, Modifier.size(22.dp))
    }
    if (open)
        ChoiceSheet(title, values, index, { open = false }, pick)
}

/** A question asked over the screen (GameConfirm in a popup). */
@Composable
fun Confirm(title: String, message: String?, confirm: String, cancel: String, action: () -> Unit, close: () -> Unit) {
    SheetPopup(close) { GameConfirm(title, message, confirm, cancel, action, close) }
}

@Composable
fun OptionsView(doc: JSONObject) {
    val store = LocalStore.current
    val tabs = doc.strings("tabs") ?: emptyList()
    val tab = doc.optInt("tab")
    val rows = doc.objects("rows")
    val buttons = doc.buttons()
    var resetting by remember { mutableStateOf(false) }
    // Where each tab was scrolled to: a tab opens at its top the first time,
    // and where it was left after that.
    val scrolled = remember { mutableStateMapOf<Int, Int>() }
    Column(Modifier.fillMaxSize().padding(start = 8.dp, end = 8.dp, top = 6.dp, bottom = 4.dp),
           verticalArrangement = Arrangement.spacedBy(8.dp)) {
        ScreenHeader(doc.str("title")) { store.send("back") }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Column(Modifier.width(220.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                tabs.forEachIndexed { i, name ->
                    MenuButton(name, selected = i == tab) { store.send("tab", mapOf("index" to i)) }
                }
            }
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                androidx.compose.runtime.key(tab) {
                    val list = rememberLazyListState(scrolled[tab] ?: 0)
                    androidx.compose.runtime.DisposableEffect(tab) {
                        onDispose { scrolled[tab] = list.firstVisibleItemIndex }
                    }
                    LazyColumn(Modifier.weight(1f).fillMaxWidth().panel(), list,
                               contentPadding = androidx.compose.foundation.layout.PaddingValues(10.dp),
                               verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        items(rows, key = { it.optInt("row") }) { OptionRow(it) }
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    buttons.named("default")?.let { b ->
                        PlateButton(b.label, Modifier.widthIn(max = 200.dp), enabled = b.enabled) { resetting = true }
                    }
                    buttons.named("accept")?.let { b ->
                        PrimaryButton(b.label, Modifier.weight(1f), enabled = b.enabled) { store.send("accept") }
                    }
                }
            }
        }
    }
    if (resetting)
        Confirm(store.tr("Вернуть значения по умолчанию?", "Restore the defaults?"), tabs.getOrNull(tab),
                store.tr("Вернуть", "Restore"), store.tr("Отмена", "Cancel"), { store.send("default") },
                { resetting = false })
}

/** One of a category's rows. */
@Composable
fun OptionRow(row: JSONObject) {
    val store = LocalStore.current
    val id = row.optInt("row")
    val enabled = row.optBoolean("enabled", true)
    when (row.str("kind")) {
        "header" -> Label(row.str("label"), Theme.heading(19), Modifier.padding(top = 6.dp))
        "toggle" -> SwitchRow(row.str("label"), row.optBoolean("on"), enabled = enabled) { on ->
            store.send("set", mapOf("row" to id, "value" to if (on) 1 else 0))
        }
        else -> {
            val values = row.strings("values") ?: emptyList()
            val index = row.intOrNull("index") ?: -1
            Row(Modifier.fillMaxWidth().heightIn(min = Theme.touch).alpha(if (enabled) 1f else 0.45f),
                verticalAlignment = Alignment.CenterVertically) {
                Label(row.str("label"), Theme.body(16), Modifier.weight(1f), lines = 2)
                Spacer(Modifier.width(8.dp))
                if (values.size <= 4 && values.all { it.length <= 12 }) {
                    Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                        values.forEachIndexed { i, name ->
                            PlateButton(name, selected = i == index, enabled = enabled) {
                                store.send("set", mapOf("row" to id, "value" to i))
                            }
                        }
                    }
                } else {
                    DropField(row.str("label"), values, index, enabled = enabled) {
                        store.send("set", mapOf("row" to id, "value" to it))
                    }
                }
            }
        }
    }
}

@Composable
fun HallOfFameView(doc: JSONObject) {
    val store = LocalStore.current
    val books = doc.strings("books") ?: emptyList()
    val book = doc.optInt("book")
    val entries = doc.strings("entries") ?: emptyList()
    val entry = doc.optInt("entry")
    val rows = doc.objects("rows")
    val columns = doc.strings("columns") ?: emptyList()
    val buttons = doc.buttons()
    var clearing by remember { mutableStateOf(false) }
    val icons = rows.any { it.str("badge_icon").isNotEmpty() }
    Column(Modifier.fillMaxSize().padding(start = 8.dp, end = 8.dp, top = 6.dp, bottom = 4.dp),
           verticalArrangement = Arrangement.spacedBy(8.dp)) {
        ScreenHeader(doc.str("title")) { store.send("press", mapOf("name" to "close")) }
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            books.forEachIndexed { i, name ->
                PlateButton(name, selected = i == book) { store.send("book", mapOf("index" to i)) }
            }
            DropField(doc.str("title"), entries, entry, Modifier.weight(1f), enabled = entries.isNotEmpty()) {
                store.send("entry", mapOf("index" to it))
            }
            buttons.named("clear")?.let { b ->
                PlateButton(b.label, enabled = b.enabled && rows.isNotEmpty()) { clearing = true }
            }
        }
        Column(Modifier.weight(1f).fillMaxWidth().panel()) {
            Row(Modifier.padding(start = 20.dp, end = 20.dp, top = 8.dp)) {
                val st = Theme.body(13, Theme.textDim)
                Label(columns.getOrNull(0) ?: "", st, Modifier.width(50.dp), align = TextAlign.Center)
                if (icons) Label(columns.getOrNull(4) ?: "", st, Modifier.width(48.dp), lines = 1)
                Label(columns.getOrNull(1) ?: "", st, Modifier.weight(1f))
                Label(columns.getOrNull(2) ?: "", st, Modifier.width(80.dp), align = TextAlign.End)
                Label(columns.getOrNull(3) ?: "", st, Modifier.width(100.dp), align = TextAlign.End)
            }
            LazyColumn(contentPadding = androidx.compose.foundation.layout.PaddingValues(8.dp),
                       verticalArrangement = Arrangement.spacedBy(4.dp)) {
                items(rows) { r ->
                    Row(Modifier.fillMaxWidth().heightIn(min = 50.dp).background(Theme.row, RoundedCornerShape(8.dp))
                            .padding(horizontal = 12.dp), verticalAlignment = Alignment.CenterVertically) {
                        Label("${r.optInt("rank")}", Theme.heading(20), Modifier.width(50.dp), align = TextAlign.Center)
                        val icon = r.str("badge_icon")
                        if (icon.isNotEmpty())
                            Box(Modifier.width(48.dp)) {
                                GameImage(icon, Modifier.size(40.dp).clip(RoundedCornerShape(6.dp)))
                            }
                        Column(Modifier.weight(1f)) {
                            Label(r.str("name"), Theme.heading(18, Theme.text))
                            if (r.str("badge").isNotEmpty())
                                Label(r.str("badge"), Theme.body(12, Theme.textDim))
                        }
                        Label("${r.optInt("days")}", Theme.body(17, weight = 500), Modifier.width(80.dp), align = TextAlign.End)
                        Label("${r.optInt("score")}", Theme.body(17, Theme.gold, 500), Modifier.width(100.dp),
                              align = TextAlign.End)
                    }
                }
            }
        }
    }
    if (clearing)
        Confirm(store.tr("Очистить результаты?", "Clear the scores?"), entries.getOrNull(entry),
                store.tr("Очистить", "Clear"), store.tr("Отмена", "Cancel"), { store.send("clear") },
                { clearing = false })
}
