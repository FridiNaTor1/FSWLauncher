#pragma once

#include "interface/crc.h"
#include "interface/location_table.h"
#include "main/location.h"
#include <string>
#include <unordered_map>

namespace fsw::pc {

// The loose releases lack several keys requested by the native profile,
// checkpoint, account and replay dialogs. Prefer the install's translations, including
// equivalent strings under other IDs. The native dialog labels below cover
// actions whose prompts were not shipped with those menus.
using MenuText = std::unordered_map<uint32_t, std::u16string>;

inline MenuText menuText(const CLocationStringTable& table, int language, bool hasEpilogues) {
    MenuText result;
    auto missing = [&](uint32_t key) { return table.CLocationHash::Find(key) == 0; };
    auto alias = [&](const char* name, uint32_t source) {
        const auto key = CalcLowerCRC(name);
        if (missing(key) && !missing(source)) result.emplace(key, table.Find(source));
    };
    alias("menu.Warnings.Loading", 0x76581b0f);
    alias("menu.General.SaveSuccess", 0xafa336be);
    alias("menu.Profile.SaveProfile", 0x1f0ee432);

    const int column = language == kLanguageGerman ? 1 : language == kLanguageFrench ? 2 :
                       language == kLanguageItalian ? 3 : language == kLanguageSpanish ? 4 : 0;
    const auto mainMenu = CalcLowerCRC("menu.Globals.MainMenu");
    if (missing(mainMenu)) {
        static constexpr const char16_t* titles[] = {
            u"Main Menu", u"Hauptmenü", u"Menu principal", u"Menu principale", u"Menú principal"};
        result.emplace(mainMenu, language == kLanguageJapanese ? u"メインメニュー" :
                                 language == kLanguageKorean ? u"메인 메뉴" : titles[column]);
    }
    const auto mismatch = CalcLowerCRC("menu.Shell.Online.NoMatch");
    if (missing(mismatch)) {
        static constexpr const char16_t* messages[] = {
            u"Passwords do not match.", u"Die Passwörter stimmen nicht überein.",
            u"Les mots de passe ne correspondent pas.", u"Le password non coincidono.",
            u"Las contraseñas no coinciden."};
        result.emplace(mismatch, language == kLanguageJapanese ? u"パスワードが一致しません。" :
                                 language == kLanguageKorean ? u"비밀번호가 일치하지 않습니다." : messages[column]);
    }
    const auto unlock = CalcLowerCRC("menu.Globals.Unlock");
    if (missing(unlock)) {
        static constexpr const char16_t* difficulty[] = {
            u"New difficulty unlocked.", u"Neuer Schwierigkeitsgrad freigeschaltet.",
            u"Nouveau niveau de difficulté débloqué.", u"Nuova difficoltà sbloccata.", u"Nueva dificultad desbloqueada."};
        static constexpr const char16_t* campaign[] = {
            u"New difficulty and epilogue unlocked.", u"Neuer Schwierigkeitsgrad und Epilog freigeschaltet.",
            u"Nouveau niveau de difficulté et épilogue débloqués.", u"Nuova difficoltà ed epilogo sbloccati.",
            u"Nueva dificultad y epílogo desbloqueados."};
        result.emplace(unlock, hasEpilogues ? campaign[column] : difficulty[column]);
    }
    struct Label {
        const char* key;
        const char16_t* text[5];
    };
    static constexpr Label labels[] = {
        {"menu.Shell.Online.JoinGame", {u"JOIN GAME", u"SPIEL BEITRETEN", u"REJOINDRE UNE PARTIE",
            u"UNISCITI ALLA PARTITA", u"UNIRSE A PARTIDA"}},
        {"menu.XBoxLive.CreateMatch.OptiMatchResultMenu.FindHost", {u"Find Host", u"Host suchen",
            u"Chercher un hôte", u"Cerca host", u"Buscar anfitrión"}},
        {"menu.Shell.Online.Logout", {u"Logout of WarriorSpy?", u"Bei WarriorSpy abmelden?",
            u"Se déconnecter de WarriorSpy ?", u"Disconnettersi da WarriorSpy?", u"¿Cerrar sesión en WarriorSpy?"}},
        {"menu.warnings.WantSave", {u"Save changes?", u"Änderungen speichern?", u"Enregistrer les modifications ?",
            u"Salvare le modifiche?", u"¿Guardar los cambios?"}},
        {"menu.Shell.Profile.SaveProfile", {u"Save profile", u"Profil speichern", u"Enregistrer le profil",
            u"Salva profilo", u"Guardar perfil"}},
        {"menu.InGame.SaveSitrep", {u"Checkpoint %s", u"Kontrollpunkt %s", u"Point de contrôle %s",
            u"Checkpoint %s", u"Punto de control %s"}},
        {"menu.warnings.save.overwriteWarning2", {u"Save here and replace any previous save?",
            u"Hier speichern und den alten Spielstand ersetzen?", u"Enregistrer ici et remplacer la sauvegarde ?",
            u"Salvare qui e sostituire il salvataggio precedente?", u"¿Guardar aquí y sustituir la partida anterior?"}},
        {"menu.InGame.UnlockBonus", {u"Bonus unlocked", u"Bonus freigeschaltet", u"Bonus débloqué",
            u"Bonus sbloccato", u"Extra desbloqueado"}},
        {"menu.Globals.Congrats", {u"Congratulations!", u"Glückwunsch!", u"Félicitations !", u"Complimenti!", u"¡Enhorabuena!"}},
        {"menu.Globals.Save", {u"Save", u"Speichern", u"Enregistrer", u"Salva", u"Guardar"}},
        {"menu.Globals.Apply", {u"Apply", u"Übernehmen", u"Appliquer", u"Applica", u"Aplicar"}},
        {"menu.Globals.ReplaysOff", {u"Replays off", u"Wiederholungen aus", u"Replays désactivés",
            u"Replay disattivati", u"Repeticiones desactivadas"}},
        {"menu.Globals.ReplaysOn", {u"Replays on", u"Wiederholungen an", u"Replays activés",
            u"Replay attivati", u"Repeticiones activadas"}},
        {"menu.Globals.Stereo", {u"Stereo", u"Stereo", u"Stéréo", u"Stereo", u"Estéreo"}},
        {"menu.Globals.Mono", {u"Mono", u"Mono", u"Mono", u"Mono", u"Mono"}},
        {"menu.Globals.Dolby", {u"Dolby", u"Dolby", u"Dolby", u"Dolby", u"Dolby"}},
        {"menu.warnings.Deleting", {u"Deleting...", u"Löschen...", u"Suppression...", u"Eliminazione...", u"Eliminando..."}},
        {"menu.General.DeleteSuccess", {u"Deleted.", u"Gelöscht.", u"Suppression terminée.", u"Eliminato.", u"Eliminado."}},
        {"menu.General.LoadSuccess", {u"Loaded.", u"Geladen.", u"Chargement terminé.", u"Caricato.", u"Carga completada."}},
        {"menu.Shell.Profile.NoDelete", {u"No profiles to delete.", u"Keine Profile zum Löschen.",
            u"Aucun profil à supprimer.", u"Nessun profilo da eliminare.", u"No hay perfiles para borrar."}},
        {"menu.Error.DeleteFail", {u"Delete failed", u"Löschen fehlgeschlagen", u"Échec de la suppression",
            u"Eliminazione non riuscita", u"Error al borrar"}},
        {"menu.Error.SaveFail", {u"Save failed", u"Speichern fehlgeschlagen", u"Échec de la sauvegarde",
            u"Salvataggio non riuscito", u"Error al guardar"}},
        {"menu.Error.LoadFail", {u"Load failed", u"Laden fehlgeschlagen", u"Échec du chargement",
            u"Caricamento non riuscito", u"Error al cargar"}},
        {"menu.Error.Adapter", {u"Network unavailable.", u"Netzwerk nicht verfügbar.", u"Réseau indisponible.",
            u"Rete non disponibile.", u"Red no disponible."}},
    };
    for (const auto& label : labels) {
        const auto key = CalcLowerCRC(label.key);
        if (missing(key)) result.emplace(key, label.text[column]);
    }
    static constexpr const char16_t* retry[] = {u"Try again?", u"Erneut versuchen?", u"Réessayer ?",
                                                 u"Riprovare?", u"¿Volver a intentarlo?"};
    for (const auto* name : {"menu.Error.LoadFailB", "menu.Error.SaveFailB", "menu.Error.DeleteFailB"}) {
        const auto key = CalcLowerCRC(name);
        if (missing(key)) result.emplace(key, retry[column]);
    }
    return result;
}
}  // namespace fsw::pc
