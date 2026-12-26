#include "game/vr_warning.h"
#include "game/objects.h"
#include "game/weapon.h"
#include "managers/random_manager.h"
#include <cstdio>

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr,"%d: %s\n",__LINE__,#c); return 1; } } while (0)
int main() {
    using namespace fsw;
    using namespace game;
    CAICellEdge edge;
    edge.v1={-1,0,0};
    edge.v2={1,0,0};
    edge.typeBits=0x40;
    edge.typeParm=1.24f;
    CCoverZone zone;
    zone.edges={&edge};
    CHECK(warning::line({0,.1f,.3f},{&zone})==edge.typeParm);
    edge.typeBits=0;
    CHECK(!std::isfinite(warning::line({},{&zone})));
    CHECK(!std::isfinite(warning::line({},{})));

    CAISoldier actor,enemy;
    actor.flags98|=0x1000;
    actor.hostileSides=2;
    enemy.side=1;
    CSoldier body;
    CWeapon gun;
    enemy.human=&body;
    body.weapons[0]=&gun;
    gun.clip=20;
    CHECK(actor.threatTracker.FireStatus()==0);
    actor.threatTracker.Incoming(actor,enemy,2);
    CHECK(actor.threatTracker.FireStatus()==3);
    auto hash=CRandomManager::Get()->HashState();
    CHECK(!std::isfinite(warning::cover(actor)));
    xr::Exposure e;
    CHECK(!e.update(1,1,false,.15f));
    CHECK(!e.update(1,2,true,.02f));
    CHECK(e.update(1,3,true,.08f) && e.visible());
    CHECK(!e.update(1,3,true,.08f));
    CHECK(!e.update(1,4,true,-.01f) && e.visible());
    CHECK(!e.update(1,5.5,true,.09f) && !e.visible());
    CHECK(!e.update(1,6,true,-.12f));
    CHECK(!e.update(1,7,true,.10f) && !e.visible());
    CHECK(!e.update(1,15,true,.10f));
    CHECK(!e.update(1,16,true,-.06f));
    CHECK(e.update(1,17,true,.10f) && e.visible());
    CHECK(!e.update(2,18,false,.23f) && !e.visible());

    for (int lang=1;lang<=10;++lang) {
        auto msg=warning::message(lang);
        CHECK(*msg.cue && *msg.danger);
    }
    CHECK(std::u16string(warning::message(42).danger)==u"PUT YOUR HEAD DOWN");
    for (int hz:{50,60,72,90,120}) {
        xr::Exposure a;
        CHECK(!a.update(1,.5,true,-.10f));
        CHECK(a.update(1,1,true,.06f));
        for (int i=1;i<=5*hz;++i) {
            double t=1.+double(i)/hz, before=a.opacity();
            CHECK(!a.update(1,t,true,.08f));
            CHECK(a.opacity()>=before && a.opacity()<=1);
            if (t<=3.5) CHECK(a.opacity()==0);
            if (t>5.1) CHECK(a.opacity()==1);
            double first=a.opacity();
            CHECK(!a.update(1,t,true,.08f) && first==a.opacity());
        }
        CHECK(!a.update(1,6.16,true,-.04f) && std::abs(a.opacity()-.5)<.001);
        CHECK(!a.update(1,6.33,true,-.04f) && a.opacity()==0);
        CHECK(!a.update(1,7,true,.09f));
        CHECK(!a.update(1,10.3,true,.09f) && std::abs(a.opacity()-.5)<.001);
        CHECK(!a.update(1,11,false,.09f) && a.opacity()==0);
    }
    // Upright all the time while his soldier kneels: the banner once, no veil, unless he asks for it
    for (bool strong:{false,true}) {
        xr::Exposure a;
        CHECK(a.update(1,1,true,.40f,strong));
        for (int i=1;i<=1200;++i) CHECK(!a.update(1,1+i/60.,true,.40f,strong));
        CHECK(!a.visible() && a.opacity()==(strong ? 1 : 0));
    }
    ini::Document doc;
    doc.set("vr","pinned_warning","off");
    xr::preferences.load(doc);
    CHECK(!xr::preferences.pinnedWarning);
    xr::preferences.save(doc);
    CHECK(*doc.find("vr","pinned_warning")=="0");
    CHECK(!xr::preferences.pinnedVeil && !doc.find("vr","pinned_veil"));
    doc.set("vr","pinned_veil","1");
    xr::preferences.load(doc);
    CHECK(xr::preferences.pinnedVeil);
    xr::WarningTone tone;
    float buffer[1024]{};
    tone.play(.75f);
    tone.mix(buffer,512);
    CHECK(*std::max_element(buffer,buffer+1024)>.04f);
    for (int i=0;i<1024;i+=2) CHECK(buffer[i]==buffer[i+1] && std::abs(buffer[i])<=.08f);
    for (int i=0;i<26;++i) tone.mix(buffer,512);
    CHECK(tone.cursor==tone.length);
    CHECK(hash==CRandomManager::Get()->HashState() && gun.clip==20);
}
