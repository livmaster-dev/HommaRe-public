// CustomGame.kt - "custom_create" (and hot seat's and the network's): the map
// and the game's settings; "custom_players" (and theirs): the players before
// the game starts. As CustomGameCreate.swift and CustomGamePlayers.swift have
// them: a tap on a row selects it at once here and asks the game to select
// it; the game's next document confirms it. A player's setting with its values
// listed picks one ("set"); without a list a tap steps to the next value.
package dev.recompkit.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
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
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import org.json.JSONObject

@Composable
fun CreateScreenView(doc: JSONObject) {
    val store = LocalStore.current
    val columns = doc.strings("columns") ?: emptyList()
    val sort = doc.optInt("sort")
    val descending = doc.optBoolean("descending")
    val maps = doc.objects("maps")
    val gameSelected = doc.optInt("selected", -1)
    var pending by remember { mutableStateOf<Int?>(null) }
    LaunchedEffect(gameSelected) { pending = null }
    val selected = pending ?: gameSelected
    val fields = doc.objects("fields")
    var settings by remember { mutableStateOf(false) }
    val buttons = doc.buttons()
    Column(Modifier.fillMaxSize().padding(start = 8.dp, end = 8.dp, top = 6.dp, bottom = 4.dp),
           verticalArrangement = Arrangement.spacedBy(8.dp)) {
        ScreenHeader(doc.str("title")) { store.send("press", mapOf("name" to "back")) }
        BoxWithConstraints(Modifier.weight(1f)) {
            // A short screen (a phone): a smaller picture and tighter settings.
            val compact = maxHeight < 350.dp
            val listWidth = maxWidth * 0.55f
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Column(Modifier.width(listWidth).fillMaxHeight().panel().padding(2.dp),
                       verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        columns.forEachIndexed { i, name ->
                            PlateButton(if (sort == i) name + if (descending) " ▾" else " ▴" else name,
                                        Modifier.weight(1f), selected = sort == i) {
                                store.send("sort", mapOf("key" to i))
                            }
                        }
                    }
                    val list = rememberLazyListState(maxOf(0, gameSelected - 2))
                    LaunchedEffect(sort, descending) { if (gameSelected >= 0) list.scrollToItem(maxOf(0, gameSelected - 2)) }
                    LazyColumn(Modifier.weight(1f), list, verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        itemsIndexed(maps) { i, m ->
                            MapRowView(m, i == selected) {
                                if (i != selected) {
                                    pending = i
                                    store.send("select", mapOf("index" to i))
                                }
                            }
                        }
                    }
                    for (t in doc.toggles())
                        SwitchRow(t.label, t.on, 14) { store.send("toggle", mapOf("id" to t.id)) }
                }
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    InfoPanel(doc.mapInfo(), compact, Modifier.weight(1f))
                    if (fields.isNotEmpty())
                        PlateButton(store.tr("Параметры игры", "Game settings"), Modifier.fillMaxWidth()) { settings = true }
                    else
                        OptionsPanel(doc, compact)
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        for (name in listOf("load", "rmg"))
                            buttons.named(name)?.let { b ->
                                PlateButton(b.label, Modifier.widthIn(max = 150.dp), enabled = b.enabled) {
                                    store.send("press", mapOf("name" to name))
                                }
                            }
                        buttons.named("create")?.let { b ->
                            PrimaryButton(b.label, Modifier.weight(1f), enabled = b.enabled && selected >= 0) {
                                store.send("press", mapOf("name" to "create"))
                            }
                        }
                    }
                }
            }
        }
    }
    doc.strOrNull("busy")?.let { BusyOverlay(it) }
    if (settings)
        SheetPopup({ settings = false }, focusable = true) {
            GameSheet(store.tr("Параметры игры", "Game settings"), 600.dp, { settings = false }) {
                Column(Modifier.heightIn(max = 320.dp).verticalScroll(rememberScrollState()),
                       verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    for (f in fields) FormFieldRow(f)
                    OptionsPanel(doc, false)
                }
            }
        }
}

/** A map in the list: its name, then its goal, players and size. */
@Composable
fun MapRowView(map: JSONObject, selected: Boolean, tap: () -> Unit) {
    Column(
        Modifier.fillMaxWidth().heightIn(min = 52.dp)
            .background(if (selected) Theme.rowSelected else Theme.row, RoundedCornerShape(8.dp))
            .border(1.5.dp, if (selected) Theme.gold else Color.Transparent, RoundedCornerShape(8.dp))
            .clickable(onClick = tap).padding(horizontal = 12.dp, vertical = 7.dp),
        verticalArrangement = Arrangement.spacedBy(2.dp),
    ) {
        Label(map.str("name"), Theme.heading(18, if (selected) Theme.gold else Theme.text), lines = 1)
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            val st = Theme.body(13, Theme.textDim)
            Label(map.str("goal"), st, Modifier.weight(1f), lines = 1)
            Label(map.str("players"), st, lines = 1)
            Box(Modifier.size(3.dp).background(Theme.textDim, CircleShape))
            Label(map.str("size"), st, lines = 1)
        }
    }
}

/** The chosen map: its picture, name, facts and description. */
@Composable
private fun InfoPanel(info: MapInfo?, compact: Boolean, modifier: Modifier) {
    Column(modifier.fillMaxWidth().panel().padding(10.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        if (info == null)
            return@Column
        if (info.preview != null) {
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                val side = if (compact) 76.dp else 104.dp
                MapPreview(info.preview, Modifier.size(side))
                Column(verticalArrangement = Arrangement.spacedBy(if (compact) 2.dp else 6.dp)) {
                    Label(info.name, Theme.heading(20), lines = 2)
                    FactsGrid(info.facts, if (compact) 12 else 14)
                }
            }
        } else {
            Label(info.name, Theme.heading(20), lines = 2)
            for (pair in info.facts.chunked(2))
                Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    for ((l, v) in pair)
                        Row(Modifier.weight(1f)) {
                            Label("$l ", Theme.body(14, Theme.textDim), lines = 1)
                            Label(v, Theme.body(14), lines = 1)
                        }
                    if (pair.size == 1) Spacer(Modifier.weight(1f))
                }
        }
        val text = info.description
        if (!text.isNullOrEmpty())
            Column(Modifier.verticalScroll(rememberScrollState())) { Label(text, Theme.body(14)) }
    }
}

/** The game's settings (the turn's time limit, the difficulty): each its value between the arrows. */
@Composable
private fun OptionsPanel(doc: JSONObject, compact: Boolean) {
    val store = LocalStore.current
    Column(Modifier.fillMaxWidth().panel().padding(horizontal = 6.dp), verticalArrangement = Arrangement.spacedBy(if (compact) 0.dp else 4.dp)) {
        for (o in doc.options())
            OptionRowView(o, if (compact) 38.dp else Theme.touch) {
                store.send("option", mapOf("id" to o.id, "index" to it))
            }
    }
}

/** A setting: its name, then its value between the arrows; with the values known, a tap lists them. */
@Composable
fun OptionRowView(option: ScreenOption, height: Dp = Theme.touch, choose: (Int) -> Unit) {
    var open by remember { mutableStateOf(false) }
    Row(Modifier.fillMaxWidth().heightIn(min = height).alpha(if (option.enabled) 1f else 0.5f),
        verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        Label(option.label, Theme.body(15, Theme.textDim), Modifier.weight(1f), lines = 1)
        Arrow("Left", option.enabled && option.index - 1 >= 0) { choose(option.index - 1) }
        val listed = option.values != null && option.values.size == option.count
        Label(option.value, Theme.body(16, weight = 500),
              Modifier.widthIn(min = 120.dp).clickable(option.enabled && listed) { open = true }, lines = 1,
              align = TextAlign.Center)
        Arrow("Right", option.enabled && option.index + 1 < option.count) { choose(option.index + 1) }
    }
    if (open && option.values != null)
        ChoiceSheet(option.label, option.values, option.index, { open = false }, choose)
}

/** The game's round arrow (a jog dial's), 40 dp in a finger's square. */
@Composable
private fun Arrow(name: String, enabled: Boolean, tap: () -> Unit) {
    Box(Modifier.size(Theme.touch).alpha(if (enabled) 1f else 0.35f).clickable(enabled, onClick = tap),
        contentAlignment = Alignment.Center) {
        GameImage(Kit.jog(name), Modifier.size(40.dp))
    }
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
fun PlayersScreenView(doc: JSONObject) {
    val store = LocalStore.current
    val players = doc.objects("players")
    val buttons = doc.buttons()
    val chat = doc.objOrNull("chat")
    var picking by remember { mutableStateOf<Pair<Int, JSONObject>?>(null) }
    var stepping by remember { mutableStateOf<Pair<Int, JSONObject>?>(null) }
    var naming by remember { mutableStateOf<JSONObject?>(null) }
    var side by remember { mutableStateOf(0) }
    Column(Modifier.fillMaxSize().padding(start = 8.dp, end = 8.dp, top = 6.dp, bottom = 4.dp),
           verticalArrangement = Arrangement.spacedBy(8.dp)) {
        ScreenHeader(doc.str("title")) { store.send("press", mapOf("name" to "back")) }
        BoxWithConstraints(Modifier.weight(1f)) {
            val cardsWidth = maxWidth * 0.62f
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                LazyColumn(Modifier.width(cardsWidth).fillMaxHeight().panel(),
                           contentPadding = androidx.compose.foundation.layout.PaddingValues(8.dp),
                           verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    itemsIndexed(players) { _, p ->
                        PlayerCard(p, { naming = p }, { cell ->
                            val values = cell.strings("values")
                            if (values != null && values.size > 1 && cell.intOrNull("index") != null)
                                picking = p.optInt("slot") to cell
                            else
                                store.send("rotate", mapOf("slot" to p.optInt("slot"), "field" to cell.optInt("field"),
                                                           "dir" to 1))
                        }, { cell -> stepping = p.optInt("slot") to cell })
                    }
                }
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Column(Modifier.weight(1f).fillMaxWidth().panel().padding(8.dp),
                           verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        if (chat != null)
                            Segments(listOf(store.tr("Карта", "Map"), store.tr("Чат", "Chat")), side) { side = it }
                        if (chat != null && side == 1)
                            ChatPanel(chat, Modifier.weight(1f), compact = true)
                        else
                            doc.mapInfo()?.let { info ->
                                MapPreview(info.preview, Modifier.fillMaxWidth().height(96.dp))
                                Label(info.name, Theme.heading(20), lines = 1)
                                Column(Modifier.verticalScroll(rememberScrollState())) { FactsGrid(info.facts) }
                            }
                    }
                    buttons.named("start")?.let { b ->
                        PrimaryButton(b.label, Modifier.fillMaxWidth(), enabled = b.enabled) {
                            store.send("press", mapOf("name" to "start"))
                        }
                    }
                }
            }
        }
    }
    doc.strOrNull("busy")?.let { BusyOverlay(it) }
    picking?.let { (slot, cell) ->
        SheetPopup({ picking = null }) {
            GameSheet(cell.str("title"), 460.dp, { picking = null }) {
                ValuePicker(cell) { index ->
                    store.send("set", mapOf("slot" to slot, "field" to cell.optInt("field"), "index" to index))
                    picking = null
                }
            }
        }
    }
    stepping?.let { (slot, cell) ->
        // A held plate: the previous and the next value, as the context menu on iOS.
        SheetPopup({ stepping = null }) {
            GameSheet(cell.str("title"), 380.dp, { stepping = null }) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    for ((label, dir) in listOf(store.tr("Предыдущий", "Previous") to 0, store.tr("Следующий", "Next") to 1))
                        PlateButton(label, Modifier.weight(1f)) {
                            store.send("rotate", mapOf("slot" to slot, "field" to cell.optInt("field"), "dir" to dir))
                            stepping = null
                        }
                }
            }
        }
    }
    naming?.let { p ->
        SheetPopup({ naming = null }, focusable = true) {
            GameSheet(store.tr("Имя игрока", "Player name"), 460.dp, { naming = null }) {
                NameSheet(p.str("name")) { name ->
                    store.send("name", mapOf("slot" to p.optInt("slot"), "text" to name))
                    naming = null
                }
            }
        }
    }
}

/** A player: its colour and name over its five settings. */
@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun PlayerCard(player: JSONObject, rename: () -> Unit, tap: (JSONObject) -> Unit, hold: (JSONObject) -> Unit) {
    val store = LocalStore.current
    val colour = Theme.players.getOrNull(player.optInt("colour")) ?: Theme.gold
    Box(Modifier.fillMaxWidth().background(Theme.well, RoundedCornerShape(Theme.radius))) {
        Box(Modifier.padding(vertical = 8.dp).width(4.dp).height(100.dp).background(colour, RoundedCornerShape(2.dp)))
        Column(Modifier.padding(8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Box(Modifier.size(12.dp).background(colour, CircleShape))
                Label(player.str("label"), Theme.heading(17, Theme.text), Modifier.weight(1f), lines = 1)
                player.strOrNull("name")?.let { name ->
                    Label("✎ " + name.ifEmpty { store.tr("Имя", "Name") }, Theme.body(15, Theme.gold, 500),
                          Modifier.heightIn(min = 32.dp).clickable(onClick = rename).padding(top = 6.dp), lines = 1)
                }
            }
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                for (cell in player.objects("cells")) {
                    val enabled = cell.optBoolean("enabled", true)
                    Box(
                        Modifier.weight(1f).heightIn(min = 68.dp).gameDisabled(!enabled)
                            .nine(Kit.khaki(false)) {}
                            .combinedClickable(enabled = enabled, onClick = { tap(cell) },
                                               onLongClick = { hold(cell) })
                            .padding(horizontal = 4.dp, vertical = 2.dp),
                        contentAlignment = Alignment.Center,
                    ) {
                        CellLabel(cell, if (cell.optInt("field") == 2) colour else null)
                    }
                }
            }
        }
    }
}

/** A setting's plate: the game's picture for its value over the value's name. */
@Composable
private fun CellLabel(cell: JSONObject, colour: Color?) {
    val field = cell.optInt("field")
    val icon = cell.strOrNull("icon")?.takeIf { it.isNotEmpty() }
    val detail = cell.strOrNull("detail")
    Column(horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(2.dp)) {
        when {
            field == 3 && icon != null -> GameImage(icon, Modifier.size(46.dp).clip(RoundedCornerShape(6.dp)))
            icon != null -> GameImage(icon, Modifier.size(if (detail == null) 34.dp else 26.dp).clip(RoundedCornerShape(5.dp)))
            field == 1 -> Label("👤", Theme.body(18, Theme.gold))
            else -> {
                Label(cell.str("title"), Theme.body(11, Theme.textDim), lines = 1)
                if (colour != null) Box(Modifier.size(14.dp).background(colour, RoundedCornerShape(3.dp)))
            }
        }
        if (!(field == 3 && icon != null))
            Label(cell.str("value"), Theme.body(13, weight = 500), lines = if (cell.str("value").contains(' ')) 2 else 1,
                  align = TextAlign.Center)
        if (!detail.isNullOrEmpty() && field != 4)
            Label(detail, Theme.body(10, Theme.textDim), lines = 1)
    }
}

/** Every value of a setting, the current one in the game's field. */
@Composable
private fun ValuePicker(cell: JSONObject, choose: (Int) -> Unit) {
    val values = cell.strings("values") ?: emptyList()
    val icons = cell.strings("icons")
    val index = cell.intOrNull("index")
    Column(Modifier.heightIn(max = 280.dp).verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(4.dp)) {
        values.forEachIndexed { i, name ->
            Row(Modifier.fillMaxWidth().heightIn(min = Theme.touch + 4.dp)
                    .then(if (i == index) Modifier.gameField() else Modifier).clickable { choose(i) }
                    .padding(horizontal = 10.dp),
                verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                icons?.getOrNull(i)?.takeIf { it.isNotEmpty() }?.let {
                    GameImage(it, Modifier.size(36.dp).clip(RoundedCornerShape(5.dp)))
                }
                Label(name, Theme.body(18, if (i == index) Theme.gold else Theme.text))
            }
        }
    }
}

/** A hot seat player's name, checked by the game's rule so its "wrong name" box never comes. */
@Composable
private fun NameSheet(start: String, done: (String) -> Unit) {
    val store = LocalStore.current
    var name by remember { mutableStateOf(start) }
    Column(verticalArrangement = Arrangement.spacedBy(10.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        GameTextField(name, { name = it }, Modifier.fillMaxWidth(), 20) { if (validName(name)) done(name.trim()) }
        Label(store.tr("От 2 до 10 букв, цифр или пробелов", "2 to 10 letters, digits or spaces"), Theme.body(14, Theme.textDim))
        PrimaryButton(store.tr("Готово", "Done"), Modifier.fillMaxWidth(), enabled = validName(name)) { done(name.trim()) }
    }
}
