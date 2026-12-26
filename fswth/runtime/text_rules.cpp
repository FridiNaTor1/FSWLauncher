#include "fswth/runtime/text_rules.h"

#include <algorithm>
#include <array>
#include <regex>
#include <span>
#include <vector>

namespace fswth::text_rules {

// "<LS>" and "<RS>" are the sticks. `keys`: only in these texts, all of them if null
struct Rule {
    const char *find, *replace, *keys = nullptr;
};

#define LESSON "pr_script.tutorial."

// The PC's button codes. Its {A} is two things: the order to fire where the consoles have {X}, else as theirs
constexpr const char *PC_FIRE = LESSON "bradley_firesector_press_x " LESSON "buddy_firesector_a1 "
        LESSON "finale_50cal_firesector " LESSON "fire_press_x " LESSON "grenades_hold_x " LESSON "grenades_select_frag "
        LESSON "info_fragm203 " LESSON "interiors_window_info";
constexpr Rule PC_BUTTONS[] = {
        {R"(\{%\})", "{A}"}, {R"(\{P\})", "{(}"}, {R"(\{E\})", "{8}"}, {R"(\{S\})", "{4}"}, {R"(\{F\})", "{6}"},
        {R"(\{N\})", "{order_type}"}};

// --- The names of the controls, every copy's ---
constexpr Rule NAMES_ENGLISH[] = {
        {R"(\{&\}( to activate)?)", "Move <LS>$1"}, {R"(\{\^\})", "move <LS>"},
        {R"([Tt]he left (thumbstick|analog stick))", "<LS>"}, {R"([Tt]he right (thumbstick|analog stick))", "<RS>"},
        {R"(the mouse or (move the )?gamepad thumbstick to (look|find))", "<RS> to $2"},
        {R"(the mouse or gamepad thumbstick)", "<LS>"}, {R"(the left mouse button / gamepad thumbstick)", "<LS>"},
        {R"((Click|Press in) <LS>( \(L3 button\))?)", "Press {order_type}"},
        {R"(Hold <LS> to zoom)", "Hold {L} to zoom"}, {R"(the left trigger)", "{L}"},
        {R"(\{L\} or use the mousewheel)", "{L}"},
        {R"(the (BACK|SELECT) button)", "{(}"}, {R"(Press (BACK|SELECT) )", "Press {(} "},
        {R"(up on the D-pad|the up directional button)", "{8}"}, {R"(left on the D-pad|the left directional button)", "{4}"},
        {R"(right on the D-pad|the right directional button)", "{6}"},
        {R"([Tt]he D-pad switches|[Tt]he directional buttons switch)", "{8} and {4} switch"},
        {R"(the D-pad|the directional buttons)", "{8} or {4}"},
        {R"(Click on (Charlie( team)?))", "Move <LS> to select $1"}, {R"(click on (Charlie|Delta))", "move <LS> to select $1"}};
constexpr Rule NAMES_GERMAN[] = {
        {R"(\{&\}(, um (den|die) [^.]*)?)", "Bewegen Sie <LS>$1"}, {R"( \{\^\})", ", bewegen Sie <LS>"},
        {R"(der linken Maustaste oder dem Ministick des Gamepads)", "<LS>"},
        {R"((den )?[Ll]inken (Analog-Stick|Ministick))", "<LS>"}, {R"((den )?rechten Analog-Stick)", "<RS>"},
        {R"(((die )?Maus oder )?(den )?Ministick des Gamepads, um (sich|ihn))", "<RS>, um $4"},
        {R"((der |die )?Maus oder (dem |den )?(Ministick des Gamepads|Gamepad-Stick))", "<LS>"},
        {R"(((den|dem) )?Ministick links)", "<LS>"}, {R"(((den|dem) )?Ministick rechts)", "<RS>"},
        {R"(Klicken Sie <LS>|Drücken Sie <LS>( \(L3-Taste\))?)", "Drücken Sie {order_type}"},
        {R"(halten Sie <LS> zum Reinzoomen)", "halten Sie {L} zum Reinzoomen"}, {R"(den Schalter links)", "{L}"},
        {R"(gedrückt, oder benutzen Sie das Mausrad)", "gedrückt"},
        {R"(die (BACK|SELECT)-Taste)", "{(}"},
        {R"((das Steuerkreuz|die Richtungstaste) (hoch|oben))", "{8}"}, {R"((das Steuerkreuz|die Richtungstaste) links)", "{4}"},
        {R"((das Steuerkreuz|die Richtungstaste) rechts|auf dem Steuerkreuz rechts)", "{6}"},
        {R"(links auf dem Steuerkreuz|Richtungstaste links)", "{4}"},
        {R"(Mit (dem Steuerkreuz|der Richtungstaste))", "Mit {8} und {4}"}, {R"(Richtungstasten benutzen)", "{8} oder {4} benutzen"},
        {R"(Klicken Sie auf ((Team )?Charlie))", "Bewegen Sie <LS>, um $1 auszuwählen"},
        {R"(klicken Sie auf (Charlie|Delta))", "bewegen Sie <LS>, um $1 auszuwählen"}};
constexpr Rule NAMES_FRENCH[] = {
        {R"(\{&\}( pour activer)?)", "Orientez <LS>$1"}, {R"(\{\^\})", "orientez <LS>"},
        {R"(le (stick|joystick) analogique gauche)", "<LS>"}, {R"(le (stick|joystick) analogique droit)", "<RS>"},
        {R"(du (stick|joystick) analogique gauche|du bouton gauche de la souris ou du joystick de la manette)", "de <LS>"},
        {R"(Déplacez la souris ou orientez le joystick de la manette pour (contrôler|le trouver))", "Orientez <RS> pour $1"},
        {R"(Déplacez la souris ou orientez le joystick de la manette)", "Orientez <LS>"},
        {R"(Orientez le joystick de votre manette ou utilisez la souris)", "Orientez <LS>"},
        {R"(en déplaçant la souris ou en orientant le joystick de la manette)", "en orientant <LS>"},
        {R"(la souris ou (de )?(le |du )?joystick de la manette|le joystick de votre manette ou la souris)", "<LS>"},
        {R"(longuement sur <LS> pour faire un zoom)", "longuement sur {L} pour faire un zoom"},
        {R"(sur <LS> \(touche L3\)|sur <LS>\.)", "sur {order_type}."}, {R"(\{order_type\}\.\.)", "{order_type}."},
        {R"(la gâchette gauche)", "{L}"}, {R"(\{L\} ou utiliser la molette de la souris)", "{L}"},
        {R"(la touche (BACK|SELECT))", "{(}"}, {R"(sur (BACK|SELECT) )", "sur {(} "},
        {R"(en haut sur le BMD|(sur )?la touche directionnelle haut)", "sur {8}"},
        {R"(à gauche sur le BMD|(sur )?la touche directionnelle gauche)", "sur {4}"},
        {R"(à droite sur le BMD|(sur )?la touche directionnelle droite)", "sur {6}"},
        {R"(Appuyez sur (le BMD|les touches directionnelles))", "Appuyez sur {8} ou {4}"},
        {R"(Le bouton multidirectionnel permet)", "{8} et {4} permettent"}, {R"(le BMD|les touches directionnelles)", "{8} et {4}"},
        {R"(Cliquez sur (le groupe Charlie|Charlie))", "Orientez <LS> pour sélectionner $1"},
        {R"(cliquer sur (Charlie))", "orienter <LS> pour sélectionner $1"},
        {R"(cliquez sur (Charlie|Delta))", "orientez <LS> pour sélectionner $1"}};
constexpr Rule NAMES_ITALIAN[] = {
        {R"(\{&\}( per attivare)?)", "Muovi <LS>$1"}, {R"(\{\^\})", "muovi <LS>"},
        {R"((il tasto sinistro del mouse o )?la levetta (analogica )?sinistra)", "<LS>"}, {R"(la levetta (analogica )?destra)", "<RS>"},
        {R"((Muovi|Usa) il mouse o la levetta del gamepad per (guardarti|trovarlo))", "Muovi <RS> per $2"},
        {R"((Muovi|Usa) il mouse o la levetta del gamepad)", "Muovi <LS>"},
        {R"((il )?mouse o la levetta del gamepad|il pulsante sinistro del mouse / la levetta del gamepad)", "<LS>"},
        {R"(premuto <LS> per avvicinare)", "premuto {L} per avvicinare"},
        {R"(Premi <LS>( \(tasto L3\))?)", "Premi {order_type}"}, {R"(il grilletto sinistro)", "{L}"},
        {R"( o usa la rotella del mouse)", ""}, {R"(il pulsante (\{.\}))", "$1"},
        {R"(il (pulsante|tasto) (BACK|SELECT))", "{(}"},
        {R"(su sul tasto direzionale|il tasto direzionale su)", "{8}"},
        {R"(sinistra sul tasto direzionale|il tasto direzionale sinistra)", "{4}"},
        {R"(destra sul tasto direzionale|il tasto direzionale destra)", "{6}"},
        {R"(Il tasto direzionale permette)", "{8} e {4} permettono"}, {R"((Premi|Usa) (il tasto direzionale|i tasti direzionali))", "Premi {8} o {4}"},
        {R"(Clicca (sulla squadra|su) Charlie)", "Muovi <LS> per selezionare Charlie"},
        {R"((clicca|fai clic) su (Charlie|Delta))", "muovi <LS> per selezionare $2"}};

// --- With the keyboard and the mouse ---
constexpr Rule KEYS_ENGLISH[] = {
        {R"(Move <LS> to activate)", "Press {move_cursor} to activate"}, {R"((To move [^.,]*, )move <LS>)", "$1press {move_cursor}"},
        {R"(move <LS> to (select|switch to) (Charlie|Delta))", "click on $2"}, {R"(Move <LS> to select (Charlie( team)?))", "Point at $1 and press {confirm}"},
        {R"(select him on the map using <LS>)", "click on him on the map"},
        {R"(Move <LS>\.)", "Point at it and press {confirm}.", LESSON "info_spawnmap"}, {R"(Move <LS>\.)", "Press {move_cursor}."},
        {R"(Move <RS> to zoom)", "Turn {wheel} to zoom"}, {R"(Move <LS> to navigate)", "Hold {left_click} and move {mouse} to navigate"},
        {R"(Hold \{L\})", "Hold {L} or turn {wheel}", LESSON "info_zooming"},
        {R"(Pull and Hold)", "Press and Hold"}, {R"((Pull) \{)", "Press {"}, {R"(A button icon)", "An icon"}};
constexpr Rule KEYS_GERMAN[] = {
        {R"(Bewegen Sie <LS>, um den Bewegungscursor)", "Drücken Sie {move_cursor}, um den Bewegungscursor"},
        {R"(Zum Bewegen des Teams <LS> bewegen)", "Zum Bewegen des Teams {move_cursor} drücken"},
        {R"(Um ein Team zu bewegen, bewegen Sie <LS>)", "Um ein Team zu bewegen, drücken Sie {move_cursor}"},
        {R"((Zum Bewegen [^.<]*)<LS> bewegen)", "$1{move_cursor} drücken"}, {R"((Zum Bewegen [^.<]*, )bewegen Sie <LS>)", "$1drücken Sie {move_cursor}"},
        {R"(bewegen Sie <LS>, um (zu )?(Charlie|Delta) (auszuwählen|zu wechseln))", "klicken Sie auf $2"},
        {R"(Bewegen Sie <LS>, um ((Team )?Charlie) auszuwählen)", "Zeigen Sie auf $1 und drücken Sie {confirm}"},
        {R"(wählen Sie ihn (mit <LS> )?auf der Radarkarte( mit <LS>)? aus)", "klicken Sie ihn auf der Radarkarte an"},
        {R"(Bewegen Sie <LS>\.)", "Zeigen Sie darauf und drücken Sie {confirm}.", LESSON "info_spawnmap"}, {R"(Bewegen Sie <LS>(?=\.|$))", "Drücken Sie {move_cursor}"},
        {R"(Bewegen Sie <RS>, um reinzuzoomen)", "Drehen Sie {wheel}, um reinzuzoomen"},
        {R"(Bewegen Sie <LS> zum Navigieren)", "Halten Sie {left_click} und bewegen Sie {mouse} zum Navigieren"},
        {R"(\{L\} (ziehen und festhalten|drücken und halten))", "{L} drücken und festhalten oder {wheel} drehen", LESSON "info_zooming"},
        {R"(\{L\} gedrückt)", "{L} gedrückt oder drehen Sie {wheel}", LESSON "info_zooming"},
        {R"(\} ziehen)", "} drücken"}, {R"(Ziehen (Sie|und halten))", "Drücken $1"}};
constexpr Rule KEYS_FRENCH[] = {
        {R"(Orientez <LS> pour activer)", "Appuyez sur {move_cursor} pour activer"},
        {R"((Pour déplacer [^.<]*, )orientez <LS>)", "$1appuyez sur {move_cursor}"},
        {R"(orienter <LS> pour sélectionner Charlie)", "cliquer sur Charlie"},
        {R"(orientez <LS> pour (sélectionner|prendre le contrôle) (d[^. ]* ?[^. ]* )?(Charlie|Delta))", "cliquez sur $3"},
        {R"(Orientez <LS> pour sélectionner ((le groupe |l'équipe )?Charlie))", "Pointez $1 et appuyez sur {confirm}"},
        {R"(sélectionnez-le sur la carte à l'aide de <LS>)", "cliquez dessus sur la carte"},
        {R"(Orientez <LS>\.)", "Pointez-la et appuyez sur {confirm}.", LESSON "info_spawnmap"}, {R"(Orientez <LS>\.)", "Appuyez sur {move_cursor}."},
        {R"(Orientez <RS> pour faire un zoom)", "Tournez {wheel} pour faire un zoom"},
        {R"(Orientez <LS> pour naviguer)", "Maintenez {left_click} et bougez {mouse} pour naviguer"},
        {R"(longuement sur \{L\})", "longuement sur {L} ou tournez {wheel}", LESSON "info_zooming"},
        {R"(Orientez <)", "Bougez <"}, {R"(orientez <)", "bougez <"}, {R"(en orientant <)", "en bougeant <"},
        {R"(à l'aide de <)", "avec <"}, {R"(Un icone bouton)", "Un icone"}};
constexpr Rule KEYS_ITALIAN[] = {
        {R"(Muovi <LS> per attivare)", "Premi {move_cursor} per attivare"}, {R"((Per (spostare|muovere) [^.<]*, )muovi <LS>)", "$1premi {move_cursor}"},
        {R"(muovi <LS> per (selezionare|passare a)[^.<]*(Charlie|Delta))", "fai clic su $2"},
        {R"(Muovi <LS> per selezionare ((la squadra )?Charlie))", "Punta $1 e premi {confirm}"},
        {R"(selezionalo sulla mappa (usando|con) <LS>)", "fai clic su di lui sulla mappa"},
        {R"(Muovi <LS>\.)", "Puntala e premi {confirm}.", LESSON "info_spawnmap"}, {R"(Muovi <LS>\.)", "Premi {move_cursor}."},
        {R"(Muovi <RS> per avvicinare)", "Gira {wheel} per avvicinare"},
        {R"(Muovi <LS> per navigare)", "Tieni premuto {left_click} e muovi {mouse} per navigare"},
        {R"(\{L\} senza rilasciare)", "{L} senza rilasciare o gira {wheel}", LESSON "info_zooming"},
        {R"(premuto \{L\})", "premuto {L} o gira {wheel}", LESSON "info_zooming"},
        {R"(compare un pulsante)", "compare un'icona"}};

// What a button of the controller is with the keyboard. A menu's page closes with Escape
constexpr const char *COVER = LESSON "fire_firesector_contingency " LESSON "precision_suppressed_cancel "
        LESSON "suppress_firesector_contingency " LESSON "suppress_suppress_cancel_pressb";
constexpr Rule KEYS[] = {
        {R"(\{B\})", "{=ESC}", LESSON "info_map"}, {R"(\{A\})", "{=LMOUSE}", LESSON "reporting_use_leftstick"},
        {R"(\{B\})", "{cover_menu}", COVER}, {R"(<[LR]S>)", "{mouse}"},
        {R"(\{A\})", "{confirm}"}, {R"(\{B\})", "{cancel}"}, {R"(\{X\})", "{fire_menu}"}, {R"(\{Y\})", "{switch_teams}"},
        {R"(\{L\})", "{zoom}"}, {R"(\{R\})", "{precision_aim}"}, {R"(\{0\})", "{team1}"}, {R"(\{1\})", "{team2}"},
        {R"(\{\(\})", "{reports}"}, {R"(\{4\})", "{soldier_left}"}, {R"(\{6\})", "{soldier_right}"},
        {R"(\{8\})", "{soldier_up}"}, {R"(\{2\})", "{soldier_down}"}};
constexpr Rule PAD[] = {{"<LS>", "{<}"}, {"<RS>", "{>}"}};
constexpr Rule FINGER[] = {
        {"<[LR]S>", "{mouse}"},
        // the first finger on the map moves it, the next one zooms
        {R"(Move \{mouse\} to zoom)", "Move a second {mouse} to zoom"}, {R"(Bewegen Sie \{mouse\}, um reinzuzoomen)", "Bewegen Sie einen zweiten {mouse}, um reinzuzoomen"},
        {R"(Bougez \{mouse\} pour faire un zoom)", "Bougez un deuxième {mouse} pour faire un zoom"}, {R"(Muovi \{mouse\} per avvicinare)", "Muovi un secondo {mouse} per avvicinare"},
        {R"(\bclick on\b)", "tap on"}, {R"(klicken Sie ihn auf der Radarkarte an)", "tippen Sie ihn auf der Radarkarte an"}, {R"(\bklicken\b)", "tippen"},
        {R"(\bcliquer\b)", "appuyer"}, {R"(\bcliquez\b)", "appuyez"}, {R"(fai clic su di lui)", "toccalo"}, {R"(fai clic su )", "tocca "}};

// The replays' and the drop-in map's legends: with the keyboard they have keys of their own
constexpr Rule MENU_KEYS[] = {
        {R"(\{X\})", "{=F}", "ui.replay.fullscreen ui.replay.showcontrols"}, {R"(\{R\})", "{=J}", "ui.replay.jumptime"},
        {R"(\{Y\})", "{=TAB}", "ui.replay.nextteam"}, {R"(\{A\})", "{=P}", "ui.replay.pause ui.replay.play"},
        {R"(\{\)\})", "{=E}", "ui.replay.entergame"}, {R"(\{B\})", "{=Q}", "ui.replay.quit"},
        {R"(\{\(\})", "{=R}", "ui.replay.restart"}, {R"(\{L\})", "{=Z}", "ui.replay.zoom"},
        {R"(\{B\})", "{cancel}", "radar.spawn.icon_cancel"}, {R"(\{<\})", "{order_type}", "radar.viewfaction"},
        {R"(\{<\})", "{left_click}", "ui.legends.selectspawn"}, {R"(\{>\})", "{left_click}", "ui.legends.movemap"},
        {R"(\{>\})", "{soldier_left} {soldier_right}", "ui.legends.selectspawncharacter"}, {R"(\{L\})", "{wheel}", "ui.legends.zoom"}};

// --- The subtitles of the battle drills' films: the Xbox and the PC speak of what a button does, the PS2 of the button ---
constexpr Rule FILMS_ENGLISH[] = {
        {R"((the )?((“|")?Action 2(”|")?( [Bb]uttons?)?|R2 button))", "{0}"}, {R"((the )?((“|")?Action 3(”|")?( [Bb]uttons?)?|L2 button))", "{1}"},
        {R"((the )?(Action|X) [Bb]utton)", "{A}"}, {R"((the )?(Cancel|Circle) [Bb]utton)", "{B}"},
        {R"((the )?(Fire Cursor|Square) [Bb]utton)", "{X}"}, {R"((the )?(Switch Team|Triangle) [Bb]utton)", "{Y}"},
        {R"((the )?(Team Select|L3) [Bb]utton)", "{order_type}"}};
constexpr Rule FILMS_GERMAN[] = {
        {R"((Einsatz|Halten|Antippen) der (?=(Aktions|X-|R2-|L2-)))", "$1 von "},
        {R"((die Tasten )?"?Aktion 2"? und "?Aktion 3"?|die Tasten R2 und L2)", "{0} und {1}"}, {R"(die R2- oder L2-Taste)", "{0} oder {1}"},
        {R"((\b(die|der) )?(Aktion 2|R2-Taste))", "{0}"}, {R"((\b(die|der) )?(Aktion 3|L2-Taste))", "{1}"},
        {R"(gedrückter (Aktionstaste|X-Taste))", "gedrücktem {A}"}, {R"((\b(die|der) )?(Aktionstaste|X-Taste))", "{A}"},
        {R"((\b(die|der) )?(Abbruchtaste|Kreis-Taste))", "{B}"}, {R"((\b(die|der) )?(Feuercursor-Taste|Quadrat-Taste))", "{X}"},
        {R"((\b(die|der) )?(Teamwechseltaste|Dreieck-Taste))", "{Y}"}, {R"((\b(die|der) )?(Teamauswahltaste|L3-Taste))", "{order_type}"},
        {R"(die entsprechende Richtung auf dem Steuerkreuz)", "die entsprechende Taste"}, {R"(entsprechenden Richtungstasten)", "entsprechenden Tasten"}};
constexpr Rule FILMS_FRENCH[] = {
        {R"(des touches (Action 2 et Action 3|R2 et L2))", "de {0} et {1}"}, {R"(la touche (Action 2|R2))", "{0}"}, {R"(la touche (Action 3|L2))", "{1}"},
        {R"(la touche (Action|X)([ ,.]))", "{A}$2"}, {R"(la touche (Annuler|Cercle))", "{B}"}, {R"(la touche (de réticule|Carré))", "{X}"},
        {R"(la touche (Changer d'équipe|Triangle))", "{Y}"}, {R"(la touche (Choix de l'équipe|L3))", "{order_type}"}};
constexpr Rule FILMS_ITALIAN[] = {
        {R"(i pulsanti Azione 2 e Azione 3)", "{0} e {1}"}, {R"(il (pulsante|tasto) (Azione 2|R2))", "{0}"}, {R"(il (pulsante|tasto) (Azione 3|L2))", "{1}"},
        {R"(il (pulsante|tasto) ([Aa]zione|X))", "{A}"}, {R"(del (pulsante|tasto) ([Aa]zione|X))", "di {A}"}, {R"(il (pulsante|tasto) (Annulla|cerchio))", "{B}"},
        {R"(il (pulsante (del )?cursore di fuoco|tasto quadrato))", "{X}"}, {R"(il (pulsante di cambio squadra|tasto triangolo))", "{Y}"},
        {R"(il (pulsante di selezione squadra|tasto L3))", "{order_type}"},
        {R"(la direzione corrispondente sul tasto direzionale)", "la direzione corrispondente"}};
// {B} opens the orders for cover and retreat there; each of them has a key of its own
constexpr Rule FILM_KEYS[] = {
        {R"(holding \{B\} and selecting the Take Cover order)", "pressing {take_cover}"},
        {R"(hold \{B\} and select the Set Fallback order)", "press {set_fallback}"},
        {R"(holding \{B\} again and select the Fallback order)", "with {fallback}"},
        {R"(\{B\} gedrückt halten und den entsprechenden Befehl auswählen)", "{take_cover} drücken"},
        {R"(\{B\} gedrückt halten und den Befehl "Rückzugposition setzen" (be)?nutzen)", "{set_fallback} drücken"},
        {R"(wieder \{B\} gedrückt halten und den Befehl "Rückzug" auswählen)", "{fallback} drücken"},
        {R"(longuement sur \{B\} et en sélectionnant l'ordre Couverture)", "sur {take_cover}"},
        {R"(longuement sur \{B\} et sélectionnez l'ordre Définir position de repli)", "sur {set_fallback}"},
        {R"(longuement sur \{B\} et en sélectionnant l'ordre Repli)", "sur {fallback}"},
        {R"(tenendo premuto \{B\} e selezionando l'ordine relativo)", "premendo {take_cover}"},
        {R"(tieni premuto \{B\} e seleziona l'ordine relativo)", "premi {set_fallback}"},
        {R"(tenendo premuto di nuovo \{B\} e selezionando l'ordine relativo)", "premendo {fallback}"},
        {R"(\{B\})", "{cover_menu}"}, {R"(\bbutton)", "key"}, {R"(\bpulsanti\b)", "tasti"}};

#undef LESSON

struct ReadyRule {
    std::regex find;
    const char *replace;
    std::vector<uint32_t> keys;
};
using Rules = std::vector<ReadyRule>;

// `bTouch`: without what only a mouse has
static Rules Prepare(std::span<const Rule> rules, bool bTouch = false) {
    Rules out;
    for (const Rule &rule : rules) {
        if (const std::string_view to = rule.replace; bTouch && (to.find("{wheel}") != to.npos || to.find("{left_click}") != to.npos))
            continue;
        ReadyRule &r = out.emplace_back(ReadyRule{std::regex(rule.find, std::regex::optimize), rule.replace, {}});
        for (std::string_view keys = rule.keys ? rule.keys : ""; !keys.empty();) {
            const size_t end = keys.find(' ');
            r.keys.push_back(CRC(std::string(keys.substr(0, end)).c_str()).crc);
            keys = end == std::string_view::npos ? std::string_view() : keys.substr(end + 1);
        }
    }
    return out;
}

static void Run(const Rules &rules, CRC key, std::string &text) {
    for (const ReadyRule &rule : rules)
        if (rule.keys.empty() || std::find(rule.keys.begin(), rule.keys.end(), key.crc) != rule.keys.end())
            text = std::regex_replace(text, rule.find, rule.replace);
}

struct Languages {
    Rules english, german, french, italian;
    const Rules &operator[](TLanguage language) const {
        static const Rules none;
        return language == LANGUAGE_ENGLISH ? english : language == LANGUAGE_GERMAN ? german
                : language == LANGUAGE_FRENCH ? french : language == LANGUAGE_ITALIAN ? italian : none;
    }
};

// A disc for one country has many texts in English for the other languages too
static void Run(const Languages &rules, TLanguage language, CRC key, std::string &text) {
    Run(rules[language], key, text);
    if (language != LANGUAGE_ENGLISH)
        Run(rules.english, key, text);
}

static const Rules &GetKeys() {
    static const Rules keys = Prepare(KEYS);
    return keys;
}

std::string Marks(CRC key, std::string_view source, TLanguage language) {
    // two spaces after a full stop on one disc, one on another
    static const std::regex spaces(" {2,}");
    static const Languages names{Prepare(NAMES_ENGLISH), Prepare(NAMES_GERMAN), Prepare(NAMES_FRENCH), Prepare(NAMES_ITALIAN)};
    static const Rules fire = Prepare(std::array{Rule{"", "", PC_FIRE}}), buttons = Prepare(PC_BUTTONS);
    std::string text = std::regex_replace(std::string(source), spaces, " ");
    const auto &fires = fire.front().keys;
    if (text.find("{X}") == std::string::npos && std::find(fires.begin(), fires.end(), key.crc) != fires.end())
        if (const size_t at = text.find("{A}"); at != std::string::npos)
            text[at + 1] = 'X';
    Run(buttons, key, text);
    Run(names, language, key, text);
    return text;
}

std::string Change(CRC key, std::string_view source, TLanguage language, Device device) {
    static const Languages keys{Prepare(KEYS_ENGLISH), Prepare(KEYS_GERMAN), Prepare(KEYS_FRENCH), Prepare(KEYS_ITALIAN)};
    static const Languages touch{Prepare(KEYS_ENGLISH, true), Prepare(KEYS_GERMAN, true), Prepare(KEYS_FRENCH, true), Prepare(KEYS_ITALIAN, true)};
    static const Rules pad = Prepare(PAD), finger = Prepare(FINGER);
    std::string text = Marks(key, source, language);
    if (device != CONTROLLER)
        Run(device == KEYBOARD ? keys : touch, language, key, text);
    Run(device == KEYBOARD ? GetKeys() : device == TOUCH ? finger : pad, key, text);
    return text;
}

std::string ChangeFilm(std::string_view source, TLanguage language, bool bKeyboard) {
    static const Languages names{Prepare(FILMS_ENGLISH), Prepare(FILMS_GERMAN), Prepare(FILMS_FRENCH), Prepare(FILMS_ITALIAN)};
    static const Rules keys = Prepare(FILM_KEYS);
    std::string text(source);
    Run(names, language, CRC(), text);
    if (bKeyboard) {
        Run(keys, CRC(), text);
        Run(GetKeys(), CRC(), text);
    }
    return text;
}

std::string ChangeMenu(CRC key, std::string_view source, bool bKeyboard) {
    static const Rules keys = Prepare(MENU_KEYS);
    std::string text(source);
    if (bKeyboard)
        Run(keys, key, text);
    return text;
}

}  // namespace fswth::text_rules
