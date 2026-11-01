// MainMenu.kt - "main_menu": the game's main menu and its panels (the main
// buttons, Single player, Multiplayer, Hot seat's modes, the campaigns and a
// campaign's missions), and "profile_name": the first profile's name; as
// MainMenu.swift has them. The 3D scene stays the game's; the panel's buttons
// stand in a column on the right, as the game has them.
package dev.recompkit.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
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
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.itemsIndexed
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import org.json.JSONObject

/** A profile's name as the game takes it: 2 to 10 letters, digits or spaces (or 1 to `max`). */
fun validName(text: String, max: Int? = null): Boolean {
    val t = text.trim()
    if (max != null)
        return t.length in 1..max
    return t.length in 2..10 && t.all { it.isLetterOrDigit() || it == ' ' }
}

/** A text field of the game's look. */
@Composable
fun GameTextField(value: String, onChange: (String) -> Unit, modifier: Modifier = Modifier, size: Int = 18,
                  secret: Boolean = false, done: () -> Unit = {}) {
    BasicTextField(
        value, onChange,
        modifier.heightIn(min = Theme.touch).gameField().padding(horizontal = 12.dp, vertical = 10.dp),
        textStyle = Theme.body(size, weight = 500),
        singleLine = true,
        cursorBrush = SolidColor(Theme.gold),
        visualTransformation = if (secret) PasswordVisualTransformation() else VisualTransformation.None,
        keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Words, autoCorrectEnabled = false,
                                          imeAction = ImeAction.Done),
        keyboardActions = KeyboardActions(onDone = { done() }),
    )
}

@Composable
fun MainMenuView(doc: JSONObject) {
    val store = LocalStore.current
    val panel = doc.str("panel")
    val profiles = doc.objOrNull("profiles")
    Box(Modifier.fillMaxSize().padding(horizontal = 8.dp, vertical = 6.dp)) {
        when (panel) {
            "campaigns", "user_campaigns" -> CampaignsPanel(doc)
            "missions" -> MissionsPanel(doc)
            else -> Box(Modifier.align(Alignment.BottomEnd)) {
                if (doc.buttons().named("back") != null)
                    BackAction { store.send("press", mapOf("name" to "back")) }
                OrnateColumn(doc.str("title"), 285.dp) {
                    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        for (b in doc.buttons())
                            MenuButton(b.label, back = b.name == "back", enabled = b.enabled) {
                                store.send("press", mapOf("name" to b.name))
                            }
                    }
                }
            }
        }
        if (doc.objOrNull("profile") != null && panel == "single")
            Box(Modifier.align(Alignment.BottomStart)) { SetupChip(doc) }
    }
    if (profiles != null)
        GameSheet(profiles.str("title"), 500.dp, { store.send("profiles", mapOf("open" to 0)) }) {
            ProfileSheet(profiles)
        }
}

/** The profile's name with Change, and the difficulty. */
@Composable
fun SetupChip(doc: JSONObject, width: Dp = 330.dp) {
    val store = LocalStore.current
    var choosing by remember { mutableStateOf(false) }
    val difficulty = doc.objOrNull("difficulty")
    Column(Modifier.width(width).panel().padding(4.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        doc.objOrNull("profile")?.let { profile ->
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Label(profile.str("name").ifEmpty { "—" }, Theme.heading(19, Theme.text), Modifier.weight(1f), lines = 1)
                if (doc.str("panel") == "single")
                    PlateButton(profile.str("change")) { store.send("profiles", mapOf("open" to 1)) }
            }
        }
        if (difficulty != null) {
            val values = difficulty.strings("values") ?: emptyList()
            val index = difficulty.optInt("index")
            Row(verticalAlignment = Alignment.CenterVertically) {
                Label(difficulty.str("label"), Theme.body(15, Theme.textDim), Modifier.weight(1f))
                Row(
                    Modifier.heightIn(min = Theme.touch).gameField().clickable { choosing = true }
                        .padding(horizontal = 12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Label(values.getOrNull(index) ?: "", Theme.body(16, weight = 500), lines = 1)
                    GameImage(Kit.dropIcon, Modifier.size(22.dp))
                }
            }
            if (choosing)
                ChoiceSheet(difficulty.str("label"), values, index, { choosing = false }) {
                    store.send("difficulty", mapOf("index" to it))
                }
        }
    }
}

/** A list of values to choose one of, as a game sheet (the iOS menu's stand-in). */
@Composable
fun ChoiceSheet(title: String, values: List<String>, chosen: Int, close: () -> Unit, choose: (Int) -> Unit) {
    SheetPopup(close) {
        GameSheet(title, 420.dp, close) {
            Column(Modifier.heightIn(max = 300.dp).verticalScroll(rememberScrollState()),
                   verticalArrangement = Arrangement.spacedBy(6.dp)) {
                values.forEachIndexed { i, v ->
                    PlateButton(v, Modifier.fillMaxWidth(), selected = i == chosen) {
                        choose(i)
                        close()
                    }
                }
            }
        }
    }
}

/** The profiles: choose one, delete one (asked first), or make a new one. */
@Composable
fun ProfileSheet(list: JSONObject) {
    val store = LocalStore.current
    var name by remember { mutableStateOf("") }
    var deleting by remember { mutableStateOf<Int?>(null) }
    val names = list.strings("names") ?: emptyList()
    val current = list.optInt("current", -1)
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Column(Modifier.heightIn(max = 190.dp).verticalScroll(rememberScrollState()),
               verticalArrangement = Arrangement.spacedBy(6.dp)) {
            names.forEachIndexed { i, n ->
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Box(
                        Modifier.weight(1f).heightIn(min = Theme.touch)
                            .then(if (i == current) Modifier.gameField() else Modifier)
                            .clickable { store.send("profile_select", mapOf("index" to i)) }
                            .padding(horizontal = 12.dp),
                        contentAlignment = Alignment.CenterStart,
                    ) {
                        Label(n, Theme.body(18, if (i == current) Theme.gold else Theme.text), lines = 1)
                    }
                    if (names.size > 1)
                        PlateButton("✕", Modifier.width(Theme.touch + 8.dp)) { deleting = i }
                }
            }
        }
        Label(list.str("new"), Theme.body(14, Theme.textDim))
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            GameTextField(name, { name = it }, Modifier.weight(1f))
            PlateButton(store.tr("Создать", "Create"), enabled = validName(name)) {
                store.send("profile_create", mapOf("text" to name.trim()))
                name = ""
            }
        }
    }
    deleting?.let { i ->
        val who = names.getOrNull(i) ?: ""
        SheetPopup({ deleting = null }) {
            GameConfirm(String.format(store.tr("Удалить профиль «%s»?", "Delete the profile %s?"), who),
                        store.tr("Сохранённые игры и успехи в кампаниях этого профиля пропадут.",
                                 "Its saved games and campaign progress go with it."),
                        store.tr("Удалить", "Delete"), store.tr("Отмена", "Cancel"),
                        { store.send("profile_delete", mapOf("index" to i)) }, { deleting = null })
        }
    }
}

/** The campaigns as cards; a locked one is dimmed. */
@Composable
fun CampaignsPanel(doc: JSONObject) {
    val store = LocalStore.current
    val campaigns = doc.objects("campaigns")
    Column(Modifier.fillMaxSize(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        ScreenHeader(doc.str("title")) { store.send("press", mapOf("name" to "back")) }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            LazyVerticalGrid(
                GridCells.Fixed(3), Modifier.weight(1f).fillMaxHeight().panel(),
                contentPadding = androidx.compose.foundation.layout.PaddingValues(8.dp),
                horizontalArrangement = Arrangement.spacedBy(10.dp), verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                itemsIndexed(campaigns) { i, c ->
                    val enabled = c.optBoolean("enabled", true)
                    Box(
                        Modifier.fillMaxWidth().heightIn(min = 118.dp).alpha(if (enabled) 1f else 0.6f)
                            .clickable(enabled) { store.send("campaign", mapOf("index" to i)) }
                            .nine(Kit.pictureFrame),
                    ) {
                        Box(Modifier.matchParentSize().padding(3.dp).clip(RoundedCornerShape(3.dp)).background(Theme.row)) {
                            GameBackdrop(c.strOrNull("picture"), Modifier.matchParentSize().alpha(0.6f))
                            Box(Modifier.matchParentSize().background(
                                Brush.horizontalGradient(listOf(Theme.row.copy(alpha = 0.95f), Theme.row.copy(alpha = 0.35f)))))
                        }
                        Column(Modifier.padding(10.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                            Label(c.str("name"), Theme.heading(19, if (enabled) Theme.gold else Theme.textDim), lines = 1)
                            Label(c.str("description"), Theme.body(12, Theme.textDim), lines = 3)
                            Row {
                                if (!enabled) Label("🔒", Theme.body(12, Theme.textDim))
                                Spacer(Modifier.weight(1f))
                                Label("${c.optInt("done")}/${c.optInt("missions")}", Theme.body(12, Theme.textDim, 500))
                            }
                        }
                    }
                }
            }
            SetupChip(doc)
        }
    }
}

/** A campaign's missions: choose one, read its story, play it. */
@Composable
fun MissionsPanel(doc: JSONObject) {
    val store = LocalStore.current
    val missions = doc.objects("missions")
    var chosen by remember { mutableStateOf<Int?>(null) }
    val current = chosen
        ?: missions.indexOfFirst { it.optBoolean("enabled", true) && !it.optBoolean("done") }.takeIf { it >= 0 }
        ?: missions.indexOfLast { it.optBoolean("enabled", true) }.takeIf { it >= 0 }
    Column(Modifier.fillMaxSize(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        ScreenHeader(doc.strOrNull("campaign") ?: doc.str("title")) { store.send("press", mapOf("name" to "back")) }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Column(Modifier.width(300.dp).fillMaxHeight().panel().verticalScroll(rememberScrollState()).padding(8.dp),
                   verticalArrangement = Arrangement.spacedBy(6.dp)) {
                missions.forEachIndexed { i, m ->
                    val enabled = m.optBoolean("enabled", true)
                    val on = i == current
                    Row(
                        Modifier.fillMaxWidth().heightIn(min = 48.dp).alpha(if (enabled) 1f else 0.5f)
                            .background(if (on) Theme.rowSelected else Theme.row, RoundedCornerShape(8.dp))
                            .border(1.5.dp, if (on) Theme.gold else Color.Transparent, RoundedCornerShape(8.dp))
                            .clickable(enabled) { chosen = i }.padding(horizontal = 12.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Label(m.str("name"), Theme.heading(18, if (on) Theme.gold else Theme.text), Modifier.weight(1f), lines = 1)
                        if (m.optBoolean("done")) Label("✔", Theme.body(16, Theme.gold))
                        else if (!enabled) Label("🔒", Theme.body(14, Theme.textDim))
                    }
                }
            }
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Column(Modifier.weight(1f).fillMaxWidth().panel().verticalScroll(rememberScrollState()).padding(10.dp),
                       verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    if (current != null && current in missions.indices) {
                        val m = missions[current]
                        GameBanner(m.strOrNull("picture"), 130.dp, fallback = missions.firstOrNull()?.strOrNull("picture"))
                        Label(m.str("name"), Theme.heading(20))
                        Label(m.str("description"), Theme.body(14))
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.Bottom) {
                    SetupChip(doc, 250.dp)
                    PrimaryButton(store.tr("Начать", "Play"), Modifier.weight(1f), enabled = current != null) {
                        current?.let { store.send("mission", mapOf("index" to it)) }
                    }
                }
            }
        }
    }
}

/** The first profile's name (and the LAN name, a password): asked in a panel at the top. */
@Composable
fun ProfileNameView(doc: JSONObject) {
    val store = LocalStore.current
    var name by remember { mutableStateOf<String?>(null) }
    val text = name ?: doc.str("text")
    val max = doc.intOrNull("max")
    val valid = validName(text, max)
    val accept = { if (valid) store.send("accept", mapOf("text" to text.trim())) }
    if (doc.strOrNull("cancel") != null)
        BackAction { store.send("cancel") }
    Box(Modifier.fillMaxSize().padding(top = 20.dp), contentAlignment = Alignment.TopCenter) {
        Column(Modifier.width(420.dp).panel().padding(4.dp), verticalArrangement = Arrangement.spacedBy(12.dp),
               horizontalAlignment = Alignment.CenterHorizontally) {
            Label(doc.str("title"), Theme.heading(24), align = TextAlign.Center)
            GameTextField(text, { name = it }, Modifier.fillMaxWidth(), 20, doc.optBoolean("secret"), accept)
            val hint = doc.str("hint")
            if (hint.isNotEmpty())
                Label(hint, Theme.body(13, Theme.textDim))
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                doc.strOrNull("cancel")?.let { c -> PlateButton(c, Modifier.weight(1f)) { store.send("cancel") } }
                PrimaryButton(doc.str("ok"), Modifier.weight(1f), enabled = valid) { accept() }
            }
        }
    }
}
