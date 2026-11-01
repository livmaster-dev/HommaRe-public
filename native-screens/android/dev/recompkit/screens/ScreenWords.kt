// ScreenWords.kt - the views' own words in German, French and Polish, by their
// English (ScreenStore.tr), as ScreenWords.swift has them. Russian and
// English are written at the call; a phrase missing here stays English.
package dev.recompkit.screens

object ScreenWords {
    val table: Map<String, Map<String, String>> = mapOf(
        "2 to 10 letters, digits or spaces" to mapOf("de" to "2 bis 10 Buchstaben, Ziffern oder Leerzeichen", "fr" to "De 2 à 10 lettres, chiffres ou espaces", "pl" to "Od 2 do 10 liter, cyfr lub spacji"),
        "Cancel" to mapOf("de" to "Abbrechen", "fr" to "Annuler", "pl" to "Anuluj"),
        "Chat" to mapOf("de" to "Chat", "fr" to "Discussion", "pl" to "Czat"),
        "Clear" to mapOf("de" to "Löschen", "fr" to "Effacer", "pl" to "Wyczyść"),
        "Clear the scores?" to mapOf("de" to "Ergebnisse löschen?", "fr" to "Effacer les scores ?", "pl" to "Wyczyścić wyniki?"),
        "Create" to mapOf("de" to "Erstellen", "fr" to "Créer", "pl" to "Stwórz"),
        "Delete" to mapOf("de" to "Löschen", "fr" to "Supprimer", "pl" to "Usuń"),
        "Delete the profile %s?" to mapOf("de" to "Profil „%s“ löschen?", "fr" to "Supprimer le profil « %s » ?", "pl" to "Usunąć profil „%s”?"),
        "Delete the save?" to mapOf("de" to "Spielstand löschen?", "fr" to "Supprimer la sauvegarde ?", "pl" to "Usunąć zapis?"),
        "Done" to mapOf("de" to "Fertig", "fr" to "Terminé", "pl" to "Gotowe"),
        "Game settings" to mapOf("de" to "Spieleinstellungen", "fr" to "Paramètres de la partie", "pl" to "Ustawienia gry"),
        "Its saved games and campaign progress go with it." to mapOf("de" to "Seine Spielstände und der Fortschritt in den Kampagnen gehen verloren.", "fr" to "Ses sauvegardes et sa progression dans les campagnes seront perdues.", "pl" to "Zapisane gry i postępy w kampaniach tego profilu przepadną."),
        "Looking for games on this network…" to mapOf("de" to "Suche Spiele in diesem Netzwerk…", "fr" to "Recherche de parties sur ce réseau…", "pl" to "Szukanie gier w tej sieci…"),
        "Map" to mapOf("de" to "Karte", "fr" to "Carte", "pl" to "Mapa"),
        "Message" to mapOf("de" to "Nachricht", "fr" to "Message", "pl" to "Wiadomość"),
        "Name" to mapOf("de" to "Name", "fr" to "Nom", "pl" to "Nazwa"),
        "Next" to mapOf("de" to "Nächster", "fr" to "Suivant", "pl" to "Następny"),
        "Play" to mapOf("de" to "Spielen", "fr" to "Jouer", "pl" to "Graj"),
        "Player name" to mapOf("de" to "Spielername", "fr" to "Nom du joueur", "pl" to "Nazwa gracza"),
        "Players" to mapOf("de" to "Spieler", "fr" to "Joueurs", "pl" to "Gracze"),
        "Previous" to mapOf("de" to "Vorheriger", "fr" to "Précédent", "pl" to "Poprzedni"),
        "Restore" to mapOf("de" to "Zurücksetzen", "fr" to "Rétablir", "pl" to "Przywróć"),
        "Restore the defaults?" to mapOf("de" to "Standardwerte wiederherstellen?", "fr" to "Rétablir les valeurs par défaut ?", "pl" to "Przywrócić ustawienia domyślne?"),
        "Send" to mapOf("de" to "Senden", "fr" to "Envoyer", "pl" to "Wyślij"),
        "started" to mapOf("de" to "läuft", "fr" to "en cours", "pl" to "trwa"),
    )
}
