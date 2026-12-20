#include "ui/discord_menu.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "interface/crc.h"
#include "main/level.h"
#include "mmi/system.h"
#include "ui/our_art.h"
#include "ui/shell.h"
#include "ui/ui_core.h"
#include "ui/ui_menu.h"

namespace ui::discord {
namespace {

LinkOpener gOpener;
bool gThreaded = false;

// One attempt at a time. The worker only touches the atomics; the log and the message box are the main thread's.
struct Attempt {
    std::thread worker;
    std::atomic<bool> running{false};
    std::atomic<int> result{0};  // 0 none, 1 opened, 2 failed
    ~Attempt() {
        if (worker.joinable()) worker.join();
    }
};
Attempt& State() {
    static Attempt attempt;
    return attempt;
}

// Open Link / Back: the Online menu's button art, its own action.
struct LinkButton final : CUIFunctionalButton {
    explicit LinkButton(const CUIFunctionalButton& style) : CUIFunctionalButton(style) {
        function = activatedFunction = updateFunction = dataRef = 0;
        focused = pressed = posAnimation = false;
        upControl = downControl = leftControl = rightControl = 0;
        textCRC = 0;
    }
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<LinkButton>(*this); }
    bool ProcessMessage(const CUIMessage& m) override {
        if (m.msg == kMsgA) {
            if (enabled && !hidden && action) {
                PlaySound(activatedSound);
                action();
            }
            return true;
        }
        return CUIFunctionalButton::ProcessMessage(m);
    }
    std::function<void()> action;
};

// The QR card, centred over the buttons; reports a failed attempt while its page is the current menu.
struct Card final : CUIControl {
    Card() : CUIControl(CalcStrCRC("CUIImageControl")) { enabled = false; }
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<Card>(*this); }
    bool ProcessMessage(const CUIMessage&) override { return false; }
    void Render() override {
        if (HiddenOrBlinkOff()) return;
        const XBSurfaceRef* s = OurArtSurface(OurArt::DiscordQr);
        if (!s || s->width <= 0 || s->height <= 0) return;
        const float h = height, w = h * float(s->width) / float(s->height);
        const float l = pos.x + (width - w) / 2, t = pos.y, r = l + w, b = t + h;
        const QuadCorner q[4] = {{l, t, 0, 0}, {l, b, 0, 1}, {r, b, 1, 1}, {r, t, 1, 0}};
        DrawQuad(&s->material, q, 0xffffffffu);
    }
    void Update(uint32_t ms) override {
        CUIControl::Update(ms);
        if (MenuManager()->GetCurrMenu() == menu && TakeFailure()) {
            UIMessageBox(0, CalcStrCRC("port.discord.openFailed"), 1);
        }
    }
};

// Layout (fractions of the 4:3 frame): the card from 6 % to 76 % of the height (above the buttons and the legend
// row at 89 %), the two buttons side by side at 81 %.
constexpr float kCardTop = .06f, kCardHeight = .70f, kButtonY = .81f, kButtonWidth = .3f;

}  // namespace

void SetLinkOpener(LinkOpener opener, bool threaded) {
    Finish();
    gOpener = std::move(opener);
    gThreaded = threaded;
}

bool CanOpenLinks() { return bool(gOpener); }

void OpenLink() {
    Attempt& a = State();
    if (!gOpener || a.running) return;
    if (a.worker.joinable()) a.worker.join();
    MMI::BootLog("Discord: opening %s", kUrl);
    a.running = true;
    auto run = [&a, opener = gOpener] {
        bool ok = false;
        try {
            ok = opener(kUrl);
        } catch (...) {
            ok = false;
        }
        a.result = ok ? 1 : 2;
        a.running = false;
    };
    if (gThreaded) a.worker = std::thread(std::move(run));
    else run();
}

bool TakeFailure() {
    const int result = State().result.exchange(0);
    if (result) MMI::BootLog("Discord: the link %s", result == 1 ? "was opened" : "could not be opened");
    return result == 2;
}

void Finish() {
    Attempt& a = State();
    if (a.worker.joinable()) a.worker.join();
}

void Open(const CUIFunctionalButton& style) {
    auto menu = std::make_shared<CUIMenu>(CalcStrCRC("DiscordMenu"));
    menu->backMenu = MenuManager()->GetCurrentMenuCRC();
    auto place = [&](std::unique_ptr<CUIControl> c, const char* name, float x, float y) {
        c->menu = menu.get();
        c->crc = CalcStrCRC(name);
        c->xPos = x;
        c->yPos = y;
        c->SetPos(x, y);
        auto* raw = c.get();
        menu->controls.emplace_back(c->crc, std::move(c));
        return raw;
    };
    auto card = std::make_unique<Card>();
    card->width = kScreenW;
    card->height = ConvertHeight(kCardHeight);
    place(std::move(card), "DiscordCard", 0, kCardTop);

    auto button = [&](const char* name, const char16_t* label, float centre, std::function<void()> action) {
        auto b = std::make_unique<LinkButton>(style);
        b->caption = label;
        b->action = std::move(action);
        b->width = ConvertWidth(kButtonWidth);
        b->hidden = false;
        b->enabled = true;
        const float top = kButtonY - b->height / (2 * kScreenH);
        return static_cast<LinkButton*>(place(std::move(b), name, centre - kButtonWidth / 2, top));
    };
    const bool canOpen = CanOpenLinks();
    LinkButton* open = button("DiscordOpenLink", u"Open Link", .33f, [] { OpenLink(); });
    LinkButton* back = button("DiscordBack", u"Back", canOpen ? .67f : .5f, [] { MenuManager()->GoBackAMenu(true); });
    // No opener on this platform: Back alone, in the middle.
    open->hidden = !canOpen;
    open->enabled = canOpen;
    if (canOpen) {
        open->leftControl = open->rightControl = open->upControl = open->downControl = back->crc;
        back->leftControl = back->rightControl = back->upControl = back->downControl = open->crc;
    }
    LinkButton* first = canOpen ? open : back;
    menu->defaultControl = first->crc;
    menu->SetFocusControl(first);
    MenuManager()->LaunchMenu(menu->Crc(), 0, 0, 1, menu);
}

}  // namespace ui::discord
