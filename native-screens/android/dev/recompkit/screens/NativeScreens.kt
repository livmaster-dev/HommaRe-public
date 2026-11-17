// NativeScreens.kt - the game's screens drawn natively over it on Android,
// as NativeScreens.swift draws them on iOS: the entry points the kit's
// RecompActivity calls by name (nativeScreen: show and hide), the store the
// views read and the commands they send back.
//
// The game keeps each of these screens alive and works it as before; it only
// stops drawing it (native/native_screens.c) and describes it every time it
// changes, as one JSON document {"screen": "<id>", ...}. The views here draw
// that document and answer with commands, {"do": "<verb>", ...}, which the
// game applies on its own thread through the screen's own paths. Nothing here
// knows the game's rules: what is allowed and what each value is called
// comes in the document.
package dev.recompkit.screens

import android.app.Activity
import android.view.View
import android.view.ViewGroup
import android.widget.RelativeLayout
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.State
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.ComposeView
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.LifecycleRegistry
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.savedstate.SavedStateRegistry
import androidx.savedstate.SavedStateRegistryController
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner
import dev.recompkit.RecompActivity
import org.json.JSONObject

/** The document the game sent last, for the view of its screen. */
class ScreenStore {
    var screen by mutableStateOf("")
        private set
    var doc by mutableStateOf<JSONObject?>(null)
        private set
    /** The interface's language, as the game's own texts are ("ru", "en"...). */
    var lang by mutableStateOf("en")
        private set
    /** Moves on with every document: a view keyed by it starts over. */
    var serial by mutableStateOf(0)
        private set
    /** The Back actions composed (BackAction), the last one up answers the system Back. */
    val backs = mutableListOf<State<() -> Unit>>()
    /** Whether the gray slate lies behind the view (SlateBackdrop): see backdrop. */
    var slate by mutableStateOf(false)
        private set
    /** Whether a game is being played: a screen only met there came last, not the main menu. */
    private var playing = false
    /** Whether the view stayed up since the last document: a question then lies over its screen. */
    private var up = false

    fun load(json: String) {
        val o = try {
            JSONObject(json)
        } catch (e: Exception) {
            println("[screens] unreadable document")
            return
        }
        val id = o.optString("screen")
        // A document there is no view for must not leave the last screen's
        // view up: its buttons would go to this one.
        if (id !in Screens.views) {
            println("[screens] no view for $id")
            doc = null
            screen = ""
            slate = false
            return
        }
        if (System.getProperty("recomp.screens.trace") != null || android.system.Os.getenv("RECOMP_TRACE_NATIVE_SCREENS") != null)
            android.util.Log.i("recomp", "[screens] doc " + json.take(3000))
        o.optString("lang").takeIf { it.isNotEmpty() }?.let { lang = it }
        if (id != screen)
            serial++
        screen = id
        doc = o
        slate = backdrop(id, o)
        up = true
    }

    /** The view hidden (NativeScreens.hide): what comes next lies over the game's own picture. */
    fun hidden() {
        up = false
    }

    /**
     * Behind the front end's screens the game leaves its own art, stretched to
     * the window's shape (a 16:9 sunset pulled square on a folding screen): the
     * slate there, except under the main menu's first panel, whose 3D scene is
     * the game's welcome. Over the map or a battle the game's picture stays
     * (its 3D keeps the window's shape): the gear's menu, saving, the skill
     * wheel, and loading or the options when a game is on. A question or the
     * profile's name keeps what lay under it: the slate only straight over a
     * screen with it, without the view hidden between.
     */
    private fun backdrop(id: String, o: JSONObject): Boolean = when (id) {
        "main_menu" -> {
            playing = false
            o.optString("panel", "main") !in setOf("main", "")
        }
        "esc_menu", "save_game", "skill_wheel" -> {
            playing = true
            false
        }
        "load_game", "options" -> !playing
        "question", "profile_name" -> up && slate
        else -> {
            playing = false
            true
        }
    }

    /** A command to the game: {"do": verb, ...args}; a tick felt unless it only follows typing. */
    fun send(verb: String, args: Map<String, Any?> = emptyMap(), feedback: Boolean = true) {
        val o = JSONObject()
        o.put("do", verb)
        for ((k, v) in args)
            o.put(k, v)
        RecompActivity.screenCommand(o.toString())
        if (feedback)
            RecompActivity.hapticTap()
    }

    /** A word of the views' own, in the game's language (ScreenWords). */
    fun tr(ru: String, en: String): String {
        if (lang.startsWith("ru"))
            return ru
        return ScreenWords.table[en]?.get(lang) ?: en
    }
}

val LocalStore = staticCompositionLocalOf<ScreenStore> { error("no screen store") }

/** The screens there are views for, by the document's "screen". */
object Screens {
    val views: Map<String, @Composable (JSONObject) -> Unit> = mapOf(
        "question" to { d -> QuestionView(d) },
        "esc_menu" to { d -> EscMenuView(d) },
        "main_menu" to { d -> MainMenuView(d) },
        "profile_name" to { d -> ProfileNameView(d) },
        "lan_name" to { d -> ProfileNameView(d) },
        "load_game" to { d -> LoadScreenView(d) },
        "save_game" to { d -> LoadScreenView(d) },
        "options" to { d -> OptionsView(d) },
        "hall_of_fame" to { d -> HallOfFameView(d) },
        "custom_create" to { d -> CreateScreenView(d) },
        "hotseat_create" to { d -> CreateScreenView(d) },
        "mp_create" to { d -> CreateScreenView(d) },
        "custom_players" to { d -> PlayersScreenView(d) },
        "hotseat_players" to { d -> PlayersScreenView(d) },
        "mp_players" to { d -> PlayersScreenView(d) },
        "duel" to { d -> DuelView(d) },
        "duel3" to { d -> DuelView(d) },
        "lan_duel" to { d -> DuelView(d) },
        "lan_duel3" to { d -> DuelView(d) },
        "lan_lobby" to { d -> LanLobbyView(d) },
        "form" to { d -> FormView(d) },
        "table" to { d -> TableView(d) },
        "skill_wheel" to { d -> SkillWheelView(d) },
    )

    /** Every screen the game can hand over (native/screens_*.c): its id, and the document it sends. */
    private val documents = mapOf(
        "question" to "question", "esc_menu" to "esc_menu", "main_menu" to "main_menu",
        "profile_name" to "profile_name", "custom_create" to "custom_create", "custom_players" to "custom_players",
        "hotseat_create" to "hotseat_create", "hotseat_players" to "hotseat_players", "load_game" to "load_game",
        "lan_load" to "load_game", "hotseat_load" to "load_game", "save_game" to "save_game",
        "lan_save" to "save_game", "hotseat_save" to "save_game", "hall_of_fame" to "hall_of_fame",
        "options" to "options", "duel" to "duel", "duel3" to "duel3", "lan_name" to "lan_name",
        "lan_lobby" to "lan_lobby", "lan_duel_lobby" to "lan_lobby", "mp_create" to "mp_create",
        "lan_duel_create" to "lan_duel", "mp_players" to "mp_players", "mp_load_players" to "mp_players",
        "ubi_login" to "form", "ubi_cdkey" to "lan_name", "ubi_channels" to "table",
    )

    /** The screens the game draws as its own here: those whose document has no view yet. */
    fun skipped(): String = documents.filter { it.value !in views }.keys.joinToString(",")
}

/** The view for the screen showing now. */
@Composable
fun ScreenRoot(store: ScreenStore) {
    CompositionLocalProvider(LocalStore provides store) {
        // Takes every touch that misses the panels, so none reaches the screen
        // the game keeps undrawn; clear, so the scene shows behind, or the
        // slate where the game's art would be stretched (ScreenStore.backdrop).
        Box(Modifier.fillMaxSize().pointerInput(Unit) { detectTapGestures { } }) {
            if (store.slate)
                SlateBackdrop()
            val doc = store.doc
            val view = Screens.views[store.screen]
            if (doc != null && view != null)
                key(store.serial, Kit.ready) { view(doc) }
        }
    }
}

/** What a ComposeView needs from its window, which SDL's activity does not give. */
private class Owner : LifecycleOwner, SavedStateRegistryOwner {
    private val registry = LifecycleRegistry(this)
    private val saved = SavedStateRegistryController.create(this)
    override val lifecycle: Lifecycle get() = registry
    override val savedStateRegistry: SavedStateRegistry get() = saved.savedStateRegistry

    init {
        saved.performRestore(null)
        registry.handleLifecycleEvent(Lifecycle.Event.ON_RESUME)
    }
}

/** The kit's side (RecompActivity.nativeScreen), on the activity's thread. */
object NativeScreens {
    private val store = ScreenStore()
    private var view: ComposeView? = null
    private var owner: Owner? = null
    private var shown = false

    @JvmStatic
    fun show(activity: Activity, parent: ViewGroup, state: String) {
        store.load(state)
        val v = view ?: ComposeView(activity).also { c ->
            Kit.warm(activity)
            val o = Owner()
            owner = o
            // Compose looks for them from the window's root down, which SDL's
            // activity (not a ComponentActivity) never set.
            for (holder in listOf(c, parent, activity.window.decorView)) {
                holder.setViewTreeLifecycleOwner(o)
                holder.setViewTreeSavedStateRegistryOwner(o)
            }
            c.setContent { ScreenRoot(store) }
            view = c
        }
        if (v.parent !== parent) {
            (v.parent as? ViewGroup)?.removeView(v)
            parent.addView(v, RelativeLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                                                          ViewGroup.LayoutParams.MATCH_PARENT))
            v.alpha = 0f
        }
        shown = true
        v.bringToFront()
        v.visibility = View.VISIBLE
        v.isClickable = true
        v.animate().cancel()
        v.animate().alpha(1f).setDuration(180).start()
    }

    /**
     * Hidden, not dropped: the game shows the screen again after a message box
     * above it, and the lists keep their place. Once faded the view leaves the
     * window, so nothing lies over the game's surface while it plays.
     */
    @JvmStatic
    fun hide() {
        shown = false
        store.hidden()
        val v = view ?: return
        v.animate().cancel()
        v.animate().alpha(0f).setDuration(120).withEndAction {
            if (v.alpha == 0f) {
                v.visibility = View.GONE
                (v.parent as? ViewGroup)?.removeView(v)
            }
        }.start()
    }

    /**
     * The system Back (RecompActivity.onBackKey): while a screen is up it is
     * its own Back, or that of the sheet over it, and nothing on a screen with
     * none (the main menu, a question without Cancel). False when no screen is
     * up: the game's Escape then.
     */
    @JvmStatic
    fun back(): Boolean {
        if (!up())
            return false
        store.backs.lastOrNull()?.value?.invoke()
        return true
    }

    /** Whether a screen is up (and takes Back and Escape). */
    @JvmStatic
    fun up(): Boolean = shown && store.doc != null

    /** The screens the game keeps drawing itself (RECOMP_NATIVE_SCREENS_SKIP). */
    @JvmStatic
    fun skipped(): String = Screens.skipped()
}
