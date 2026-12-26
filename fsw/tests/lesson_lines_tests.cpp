// The lessons' spoken lines of one install: `lesson_lines_tests <environment variable naming the install> [print]` (exit 77 when
// it is not set; print: the English ones as they are in a headset for bare hands). On the touch screen and with keyboard and mouse no subtitle names a pad's button or stick any more, in
// any language the install has (main/menu_text.h, Spoken; the rows are in data/text/say-<CODE>.txt); with a pad every line
// is the release's own.
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "game/lesson_vr.h"
#include "game/objects.h"
#include "interface/location_table.h"
#include "main/fswfile.h"
#include "main/level.h"
#include "main/location.h"
#include "main/menu_text.h"
#include "main/mission_load.h"
#include "main/settings.h"
#include "mmi/system.h"
#include "interface/crc.h"
#include "utility/zero_file.h"

int main(int argc, char** argv) {
    namespace mt = fsw::menutext;
    const char* root = argc > 1 ? std::getenv(argv[1]) : nullptr;
    if (!root || !*root) {
        std::printf("lesson_lines_tests: %s not set, skipped\n", argc > 1 ? argv[1] : "no variable");
        return 77;
    }
    MMI::SetBOLTPath(root);
    MMI::SetBootLogSink([](const char*) {});
    ResetFSWFileSystem();
    GameState state;
    if (!LoadLevel(GetPakFilePath("training1").c_str(), state)) {
        std::fprintf(stderr, "the lessons' level does not load\n");
        return 1;
    }
    InitLevel();
    // what the pads' buttons and sticks are called in the lines (" 1": ends a key's name in this test, see the labeler)
    const std::vector<const char*> sticks = {"L1", "L2", "R1", "R2"};
    const std::map<int, std::vector<const char*>> names = {
        {kLanguageEnglish, {"the X b", "the A b", "the B b", "the Y b", "the Square", "the Circle b", "Triangle", "analog", "thumbstick",
                            "trigger", "D-pad", "directional b", "Black b", "White b", "ress X", "ress A ", "ress A.", "ress B ", "hold X"}},
        {kLanguageGerman, {"X-Taste", "A-Taste", "B-Taste", "Y-Taste", "Dreieck-", "Dreiecks-", "Kreis-", "Quadrat-", "Stick", "stick",
                           "Richtungstast", "Steuerkreuz", "Schalter", "schwarze Taste", "weiße Taste"}},
        {kLanguageFrench, {"touche X", "touche A ", "touche \"A", "touche B", "touche Y", "Triangle", "Cercle", "Carré", "joystick", "stick ",
                           "directionnel", "gâchette", "touche noire", "touche blanche"}},
        {kLanguageSpanish, {"botón X", "botón A ", "botón \"A", "botón B", "botón Y", "Triángulo", "Círculo", "Cuadrado", "stick",
                            "de dirección.", "mando de dir", "disparador", "botón negro", "botón blanco"}},
        {kLanguageItalian, {"tasto X", "tasto A ", "tasto \"A", "tasto B", "tasto Y", "pulsante", "Triangolo", "tasto Cerchio", "Quadrato",
                            "levetta", "direzional", "grilletto"}},
        {kLanguageJapanese, {"×ボタン", "○ボタン", "□ボタン", "△ボタン", "A ボタン", "B ボタン", "X ボタン", "Y ボタン", "a ボタン", "x ボタン",
                             "スティック", "トリガ", "方向キー", "方向パッド", "白ボタン", "黒ボタン"}},
        {kLanguageKorean, {"X 버튼", "네모", "세모", "동그란", "X 단추", "A 단추", "B 단추", "Y 단추", "색 단추", "스틱", "트리거", "방향키", "방향 패드"}},
    };
    // the keys' names, as no line has them
    mt::SetLabeler([](std::u16string_view token) { return u"<" + std::u16string(token.substr(0, 3)) + u">"; });
    int bad = 0, lines = 0, changed = 0, languages = 0;
    for (const auto& [language, words] : names) {
        const auto* lip = ZeroFile::FindMemFile((std::string(LocationGetLanguageName(language)) + ".lip").c_str());
        if (!lip) continue;
        ++languages;
        const bool xbox = CurrentLevel()->pak.Pc();
        const int before = changed;
        const uint32_t count = lip->size > 4 ? uint32_t(lip->data[0] | lip->data[1] << 8) : 0;
        for (uint32_t i = 0; i < count; ++i) {
            const uint8_t* record = lip->data + 4 + 12 * size_t(i);
            const int sound = record[0] | record[1] << 8;
            if (!(sound > 1010 && sound < 1220) && !(sound >= 6000 && sound < 6120)) continue;  // (the instructors)
            const std::u16string line = fsw::game::SubtitleFromLip(lip->data, lip->size, sound);
            if (line.empty()) continue;
            ++lines;
            mt::SetTouch(false), mt::SetKeyboard(false);
            // (bare hands in a headset: the signs)
            if (language == kLanguageEnglish) {
                mt::SetHeadset(mt::Headset::Hands);
                const std::string text = LocationToUtf8(fsw::xr::lesson::wording(mt::Spoken(language, xbox, line), true).c_str());
                mt::SetHeadset(mt::Headset::None);
                if (argc > 2 && text != LocationToUtf8(line.c_str())) std::printf("%d  %s\n", sound, text.c_str());  // (to read them)
                for (const auto* list : {&words, &sticks})
                    for (const char* word : *list)
                        if (text.find(word) != text.npos) {
                            ++bad;
                            std::fprintf(stderr, "sound %d, hands: still \"%s\": %s\n", sound, word, text.c_str());
                        }
            }
            if (mt::Spoken(language, xbox, line) != line) ++bad, std::fprintf(stderr, "language %d, sound %d: the pad's line changed\n", language, sound);
            for (const bool touch : {true, false}) {
                mt::SetTouch(touch), mt::SetKeyboard(!touch);
                const std::u16string said = mt::Spoken(language, xbox, line);
                changed += said != line;
                const std::string text = LocationToUtf8(said.c_str());
                for (const auto* list : {&words, &sticks})
                    for (const char* word : *list)
                        if (text.find(word) != text.npos) {
                            ++bad;
                            std::fprintf(stderr, "language %d, sound %d, %s: still \"%s\"\n", language, sound, touch ? "touch" : "keyboard", word);
                        }
                if (touch && text.find('<') != text.npos) ++bad, std::fprintf(stderr, "language %d, sound %d: a key on touch\n", language, sound);
            }
        }
        if (changed - before < 150) ++bad, std::fprintf(stderr, "language %d: only %d lines changed\n", language, changed - before);
    }
    // The first lesson's board for bare hands: every goal says what the hands do, none names a button, the zoom or a place on a screen.
    mt::SetTouch(false), mt::SetKeyboard(false), mt::SetHeadset(mt::Headset::Hands);
    for (const char* goal : {"WP", "WP2x2", "WPCorner", "CornerIcon", "MoveCancel", "FaceWest", "FaceEast", "FaceNorth", "FaceSouth", "ZoomSniper", "SavePoint", "Exit", "ZoomHere"})
        for (const char* length : {"", "Short_"}) {
            const std::string lesson = std::string(goal) == "ZoomHere" ? "script.trainingAll.OBJ_" : "script.training1_0.L1_OBJ_", key = lesson + length + goal;
            const char16_t* found = LocationGetString(CalcStrCRC(key.c_str()));
            const std::string text = found ? LocationToUtf8(found) : std::string();
            if (argc > 2) std::printf("%s  %s\n", key.c_str(), text.c_str());
            if (text.empty()) ++bad, std::fprintf(stderr, "%s: no text\n", key.c_str());
            for (const char* word : {"{", "utton", "zoom", "Zoom", "screen", "ress ", "stick", "compass"})
                if (text.find(word) != text.npos) ++bad, std::fprintf(stderr, "%s, hands: still \"%s\": %s\n", key.c_str(), word, text.c_str());
        }
    mt::SetHeadset(mt::Headset::None);
    std::printf("lesson_lines_tests: %d languages, %d lines, %d wordings, %d failures\n", languages, lines, changed, bad);
    return bad || !languages ? 1 : 0;
}
