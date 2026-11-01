// Question.kt - "question": a game question (the game's message box) as a
// native popup over whatever is behind it, and "esc_menu": the gear button's
// menu on the adventure map and in battle; as Question.swift and
// EscMenu.swift have them.
package dev.recompkit.screens

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import org.json.JSONObject

@Composable
fun QuestionView(doc: JSONObject) {
    val store = LocalStore.current
    val buttons = doc.buttons()
    if (buttons.named("cancel") != null)
        BackAction { store.send("cancel") }
    Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
        Column(
            Modifier.width(440.dp).panel().padding(8.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            val title = doc.str("title")
            if (title.isNotEmpty())
                Label(title, Theme.heading(24), align = TextAlign.Center)
            val text = doc.str("text")
            if (text.isNotEmpty())
                Label(text, Theme.body(17), Modifier.fillMaxWidth(), lines = 10, align = TextAlign.Center)
            Row(Modifier.padding(top = 4.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                buttons.named("cancel")?.let { b ->
                    PlateButton(b.label, Modifier.weight(1f)) { store.send("cancel") }
                }
                buttons.named("ok")?.let { b ->
                    PrimaryButton(b.label, Modifier.weight(1f)) { store.send("ok") }
                }
            }
        }
    }
}

/** The ornate frame round a column, its title in blue ink on the frame's parchment strip. */
@Composable
fun OrnateColumn(title: String, width: androidx.compose.ui.unit.Dp, content: @Composable () -> Unit) {
    Box(Modifier.width(width)) {
        Box(
            Modifier.fillMaxWidth().framed(Kit.ornate, Kit.ornateFill,
                                           androidx.compose.foundation.layout.PaddingValues(29.dp, 50.dp, 30.dp, 31.dp)),
        ) { content() }
        Label(title, Theme.heading(22, Theme.ink), Modifier.fillMaxWidth().padding(top = 21.dp, start = 30.dp, end = 30.dp),
              lines = 1, align = TextAlign.Center)
    }
}

@Composable
fun EscMenuView(doc: JSONObject) {
    val store = LocalStore.current
    val buttons = doc.buttons()
    val items = buttons.filter { it.name != "return_to_game" }
    buttons.named("return_to_game")?.let { b -> BackAction { store.send("press", mapOf("name" to b.name)) } }
    Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
        OrnateColumn(doc.str("title"), 505.dp) {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                for (pair in items.chunked(2))
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        for (b in pair)
                            MenuButton(b.label, Modifier.weight(1f), enabled = b.enabled) {
                                store.send("press", mapOf("name" to b.name))
                            }
                        if (pair.size == 1)
                            Box(Modifier.weight(1f))
                    }
                buttons.named("return_to_game")?.let { back ->
                    PrimaryButton(back.label, Modifier.fillMaxWidth().padding(top = 4.dp), enabled = back.enabled) {
                        store.send("press", mapOf("name" to back.name))
                    }
                }
            }
        }
    }
}
