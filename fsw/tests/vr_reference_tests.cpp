#include "ui/vr_reference.h"
#include "platform/xr_preferences.h"
#include "ui/ui_kbm.h"
#include "zero/input.h"
#include "ui/display_menu.h"
#include "ui/ui_menu.h"
#include "interface/crc.h"
#include "main/menu_text.h"
#include <cstdio>
#include <cstring>

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr,"%d: %s\n",__LINE__,#c); return 1; } } while (0)
int main() {
    using namespace ui::reference;
    using fsw::xr::preferences;
    // Both pages, bare hands and controllers: a row's own name, where it goes and what it does, and how it is done
    for (bool controllers:{false,true}) {
        const auto how=[&](const Entry& e) { return controllers ? controller(e.prompt) : guides[e.prompt].hands; };
        for (auto& e:entries(controllers)) {
            CHECK(how(e) && *how(e) && *e.effect && *e.context);
            for (int i=1;i<=kLanguageRussian;++i) CHECK(name(e.title,i) && *name(e.title,i));
            CHECK(name(e.title,kLanguageCustom)==name(e.title,kLanguageEnglish));
        }
        // ... in every language with a table of the port's captions
        for (int language:{kLanguageFrench,kLanguageGerman,kLanguageSpanish,kLanguageItalian,kLanguageJapanese,kLanguageKorean,kLanguageRussian}) {
            fsw::menutext::Setup(language);
            for (auto& e:entries(controllers)) for (const char* text:{e.context,e.effect,how(e)})
                if (std::strlen(text)>1 && !fsw::menutext::Translate(std::string_view(text))) {
                    std::fprintf(stderr,"language %d: no \"%s\"\n",language,text);
                    return 1;
                }
        }
    }
    fsw::menutext::Clear();
    // Every sign has its row, and only one
    for (auto sign:{fsw::xr::Sign::MoveOut,fsw::xr::Sign::Bound,fsw::xr::Sign::Halt,fsw::xr::Sign::Cover,fsw::xr::Sign::Face,fsw::xr::Sign::CeaseFire,fsw::xr::Sign::Cancel}) {
        int rows=0;
        for (auto& e:entries(false)) rows+=guides[e.prompt].sign==sign;
        CHECK(rows==1);
    }
    fsw::stereo::enabled=true;
    g_IsInShell=1;
    CHECK(ui::kbm::ButtonLegend());
    CHECK(std::u16string(ui::kbm::VrLegend(1))==u"Y");
    fsw::xr::indexButtons=true;
    CHECK(std::u16string(ui::kbm::VrLegend(1))==u"L-B");
    g_IsInShell=0;
    CHECK(std::u16string(ui::kbm::VrLegend(1))==u"R-B");
    fsw::xr::indexButtons=fsw::stereo::enabled=false;
    fsw::ini::Document doc;
    auto* mm=MenuManager();
    auto menu=std::make_shared<CUIMenu>(CalcStrCRC("ControlsMenu"));
    mm->LaunchMenu(menu->Crc(),0,0,1,menu);
    auto send=[&](const char* key,int msg) {
        auto* c=mm->FindControl(CalcStrCRC(key));
        return c && c->ProcessMessage({1,msg,0});
    };
    const auto text=[&](const char* key) {
        auto* c=dynamic_cast<CUIStaticControl*>(mm->FindControl(CalcStrCRC(key)));
        return c ? c->text : std::string();
    };
    // Its page: one row after the other and round again; how the hands give orders
    for (bool controllers:{false,true}) {
        ui::OpenVrReference(controllers);
        const auto rows=entries(controllers);
        for (size_t i=0;i<=rows.size();++i) {
            const auto& e=rows[i%rows.size()];
            CHECK(text("Context")==e.context && text("Result")==e.effect);
            CHECK(text("Gesture")==(controllers ? controller(e.prompt) : guides[e.prompt].hands));
            CHECK(send("Command",kMsgRight));
        }
        CHECK(send("Command",kMsgLeft) && send("Command",kMsgLeft) && text("Result")==rows.back().effect);
        if (controllers) {
            CHECK(!mm->FindControl(CalcStrCRC("Quick orders")));
        } else {
            CHECK(send("Quick orders",kMsgA) && send("Rifle at the left",kMsgA) && preferences.quickOrders && preferences.leftRifle);
            preferences.save(doc);
            preferences={};
            preferences.load(doc);
            CHECK(preferences.quickOrders && preferences.leftRifle);
            CHECK(send("DefaultButton",kMsgA) && !preferences.quickOrders && !preferences.leftRifle);
        }
        CHECK(send("BackButton",kMsgA) && mm->GetCurrMenu()==menu.get());
    }
    // The headset's own page: the refresh rates that its display offers, before them its own choice
    fsw::xr::refreshRates={72,90,120};
    fsw::xr::dynamicEyesOffered=fsw::xr::wideHandsOffered=true;
    ui::OpenDisplayMenu();
    CHECK(send("HeadsetButton",kMsgA));
    CHECK(send("Refresh rate",kMsgRight) && preferences.refresh==72);
    CHECK(send("Refresh rate",kMsgLeft) && send("Refresh rate",kMsgLeft) && preferences.refresh==120);
    CHECK(send("Dynamic resolution",kMsgRight));
    // Seated and turning smoothly for this run only, by the launcher: the page shows it and takes over
    fsw::xr::options.seated=fsw::xr::options.smooth=true;
    CHECK(fsw::xr::seated() && fsw::xr::smoothTurn() && !preferences.seated && !preferences.smoothTurn);
    CHECK(send("Posture",kMsgRight) && !fsw::xr::seated() && send("Posture",kMsgRight) && preferences.seated && !fsw::xr::options.seated);
    CHECK(send("Turning",kMsgRight) && !fsw::xr::smoothTurn());
    // Hands out of view: the headset's no shows by itself. On again asks it again, the other way turns it off.
    using fsw::xr::WideHands;
    using fsw::xr::wideHands;
    auto shown=[&](const char* key) {
        auto* c=dynamic_cast<CUIMultipleFunctionalButton*>(mm->FindControl(CalcStrCRC(key)));
        if (!c) return std::u16string();
        c->Render();
        return c->label;
    };
    CHECK(shown("Hands out of view")==u"Off" && send("Hands out of view",kMsgRight) && preferences.wideHands && wideHands==WideHands::Off);
    for (auto state:{WideHands::Asking,WideHands::On}) {
        wideHands=state;
        CHECK(shown("Hands out of view")==u"On");
    }
    wideHands=WideHands::Refused;
    CHECK(shown("Hands out of view")==u"Not allowed" && send("Hands out of view",kMsgRight) && preferences.wideHands && wideHands==WideHands::Off);
    wideHands=WideHands::Refused;
    CHECK(send("Hands out of view",kMsgLeft) && !preferences.wideHands && wideHands==WideHands::Off && shown("Hands out of view")==u"Off");
    CHECK(send("Hands out of view",kMsgA) && preferences.wideHands);
    preferences.save(doc);
    preferences={};
    preferences.load(doc);
    CHECK(preferences.refresh==120 && preferences.dynamicEyes && preferences.seated && !preferences.smoothTurn && !doc.find("vr","smooth_turn"));
    CHECK(preferences.wideHands);
    CHECK(send("DefaultButton",kMsgA) && preferences.refresh==0 && !preferences.dynamicEyes && !fsw::xr::seated() && !preferences.wideHands);
    for (auto [text,hz]:{std::pair{"90 Hz",0},{"9999",240},{"90",90}}) {
        doc.set("vr","refresh_rate",text);
        preferences.load(doc);
        CHECK(preferences.refresh==hz);
    }
    preferences={};
    mm->ClearMenuStack();
}
