// Model.kt - reading the documents the game sends (native/native_screens.c
// writes them), as Model.swift decodes them: the parts the screens share.
// Every text is the game's own, in its language, with its markup taken out.
package dev.recompkit.screens

import org.json.JSONArray
import org.json.JSONObject

/** One of the screen's own buttons: its message name, the game's label, whether it is enabled. */
data class ScreenButton(val name: String, val label: String, val enabled: Boolean)

fun JSONObject.str(key: String, fallback: String = ""): String =
    if (has(key) && !isNull(key)) optString(key, fallback) else fallback

fun JSONObject.strOrNull(key: String): String? = if (has(key) && !isNull(key)) optString(key) else null

fun JSONObject.intOrNull(key: String): Int? = if (has(key) && !isNull(key)) optInt(key) else null

fun JSONObject.objOrNull(key: String): JSONObject? = if (has(key) && !isNull(key)) optJSONObject(key) else null

fun JSONObject.objects(key: String): List<JSONObject> {
    val a = optJSONArray(key) ?: return emptyList()
    return (0 until a.length()).mapNotNull { a.optJSONObject(it) }
}

fun JSONObject.strings(key: String): List<String>? {
    val a = optJSONArray(key) ?: return null
    return (0 until a.length()).map { a.optString(it) }
}

fun JSONArray.strings(): List<String> = (0 until length()).map { optString(it) }

fun JSONObject.buttons(key: String = "buttons"): List<ScreenButton> =
    objects(key).map { ScreenButton(it.str("name"), it.str("label"), it.optBoolean("enabled", true)) }

fun List<ScreenButton>.named(name: String): ScreenButton? = firstOrNull { it.name == name }

/** A line of a map's facts, written as a pair: ["Игроков:", "4 (против всех)"]. */
fun JSONObject.facts(key: String = "facts"): List<Pair<String, String>> {
    val a = optJSONArray(key) ?: return emptyList()
    return (0 until a.length()).mapNotNull { i ->
        a.optJSONArray(i)?.let { it.optString(0) to it.optString(1) }
    }
}

/** The chosen map as the game describes it. */
data class MapInfo(val name: String, val facts: List<Pair<String, String>>, val descriptionTitle: String?,
                   val description: String?, val preview: String?)

fun JSONObject.mapInfo(key: String = "info"): MapInfo? = objOrNull(key)?.let {
    MapInfo(it.str("name"), it.facts(), it.strOrNull("description_title"), it.strOrNull("description"),
            it.strOrNull("preview"))
}

/** A setting with a list of values (the turn's time limit, the difficulty). */
data class ScreenOption(val id: String, val label: String, val values: List<String>?, val value: String,
                        val index: Int, val count: Int, val enabled: Boolean)

fun JSONObject.options(key: String = "options"): List<ScreenOption> = objects(key).map {
    ScreenOption(it.str("id"), it.str("label"), it.strings("values"), it.str("value"), it.optInt("index"),
                 it.optInt("count"), it.optBoolean("enabled", true))
}

/** An on-off setting ("mp_maps": the multiplayer maps listed too). */
data class ScreenToggle(val id: String, val label: String, val on: Boolean)

fun JSONObject.toggles(key: String = "toggles"): List<ScreenToggle> =
    objects(key).map { ScreenToggle(it.str("id"), it.str("label"), it.optBoolean("on")) }
