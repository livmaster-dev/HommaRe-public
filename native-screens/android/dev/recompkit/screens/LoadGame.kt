// LoadGame.kt - "load_game" (and its LAN and hot seat kinds): the saves, newest
// first, and the chosen one's picture, facts and description, Load, and
// Delete asked first; "save_game" is the same with the save's name above the
// details: a tapped save fills it, and Save writes under the name typed. As
// LoadGame.swift has them.
package dev.recompkit.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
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
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.unit.dp
import org.json.JSONObject

@Composable
fun LoadScreenView(doc: JSONObject) {
    val store = LocalStore.current
    val saves = doc.objects("saves")
    val gameSelected = doc.optInt("selected", -1)
    val buttons = doc.buttons()
    val saving = doc.has("name") && !doc.isNull("name")
    var pending by remember { mutableStateOf<Int?>(null) }
    var typed by remember { mutableStateOf<String?>(null) }
    var deleting by remember { mutableStateOf(false) }
    // The game moved its selection (and copied the tapped save's name).
    LaunchedEffect(gameSelected) {
        pending = null
        typed = null
    }
    val selected = pending ?: gameSelected
    val name = typed ?: doc.str("name")
    Column(Modifier.fillMaxSize().padding(start = 8.dp, end = 8.dp, top = 6.dp, bottom = 4.dp),
           verticalArrangement = Arrangement.spacedBy(8.dp)) {
        ScreenHeader(doc.str("title")) { store.send("back") }
        BoxWithConstraints(Modifier.weight(1f)) {
            val half = maxWidth * 0.5f
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                val list = rememberLazyListState(if (gameSelected >= 0) gameSelected else 0)
                LazyColumn(Modifier.width(half).fillMaxHeight().panel(), list,
                           contentPadding = androidx.compose.foundation.layout.PaddingValues(8.dp),
                           verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    itemsIndexed(saves) { i, save ->
                        SaveRow(save, i == selected) {
                            // Save: the highlighted row too, to save over it.
                            if (i != selected || saving) {
                                pending = i
                                typed = null
                                store.send("select", mapOf("index" to i))
                            }
                        }
                    }
                    if (doc.optBoolean("reading"))
                        item { Label("…", Theme.heading(24), Modifier.padding(16.dp)) }
                }
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (saving)
                        BasicTextField(
                            name,
                            { new ->
                                typed = new
                                store.send("name", mapOf("text" to new), feedback = false)
                            },
                            Modifier.fillMaxWidth().heightIn(min = Theme.touch).gameField()
                                .padding(horizontal = 12.dp, vertical = 10.dp),
                            textStyle = Theme.body(18, weight = 500),
                            singleLine = true,
                            cursorBrush = SolidColor(Theme.gold),
                            keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Sentences,
                                                              autoCorrectEnabled = false),
                        )
                    SaveDetails(doc.mapInfo(), Modifier.weight(1f))
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        buttons.named("delete")?.let { b ->
                            PlateButton(b.label, Modifier.widthIn(max = 150.dp), enabled = b.enabled) { deleting = true }
                        }
                        buttons.named("load")?.let { b ->
                            PrimaryButton(b.label, Modifier.weight(1f), enabled = b.enabled) { store.send("load") }
                        }
                        buttons.named("save")?.let { b ->
                            PrimaryButton(b.label, Modifier.weight(1f), enabled = b.enabled && name.isNotBlank()) {
                                store.send("save", mapOf("text" to name))
                            }
                        }
                    }
                }
            }
        }
    }
    if (deleting)
        Confirm(store.tr("Удалить сохранение?", "Delete the save?"), saves.getOrNull(selected)?.str("name"),
                store.tr("Удалить", "Delete"), store.tr("Отмена", "Cancel"), { store.send("delete") },
                { deleting = false })
}

@Composable
private fun SaveRow(save: JSONObject, selected: Boolean, tap: () -> Unit) {
    Column(
        Modifier.fillMaxWidth().heightIn(min = 52.dp)
            .background(if (selected) Theme.rowSelected else Theme.row, RoundedCornerShape(8.dp))
            .border(1.5.dp, if (selected) Theme.gold else Color.Transparent, RoundedCornerShape(8.dp))
            .clickable(onClick = tap).padding(horizontal = 12.dp, vertical = 7.dp),
        verticalArrangement = Arrangement.spacedBy(2.dp),
    ) {
        Label(save.str("name"), Theme.heading(18, if (selected) Theme.gold else Theme.text), lines = 1)
        Row {
            Label(save.str("map"), Theme.body(13, Theme.textDim), Modifier.weight(1f), lines = 1)
            Spacer(Modifier.width(6.dp))
            Label(save.str("date"), Theme.body(13, Theme.textDim), lines = 1)
        }
    }
}

/** The chosen save's (or map's) picture, name, facts and description. */
@Composable
fun SaveDetails(info: MapInfo?, modifier: Modifier = Modifier) {
    Column(modifier.fillMaxWidth().panel().padding(10.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        if (info != null) {
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                MapPreview(info.preview, Modifier.size(150.dp, 112.dp))
                Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Label(info.name, Theme.heading(19), lines = 2)
                    FactsGrid(info.facts)
                }
            }
            val text = info.description
            if (!text.isNullOrEmpty())
                Column(Modifier.verticalScroll(rememberScrollState())) { Label(text, Theme.body(14)) }
        }
    }
}
