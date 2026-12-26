#include "fswth/hud/hud_misc/HUDSubtitle.h"

#include <string>

#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/runtime/unported.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

[[maybe_unused]] static ZeroRenderState renderStates[10] = {ZeroRenderState(ZERO_RENDERSTATE_ZBIAS, 0),
        ZeroRenderState(ZERO_RENDERSTATE_DIFFUSEMATERIALSOURCE, 1), ZeroRenderState(ZERO_RENDERSTATE_COLORVERTEX,
        1), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
bool HUDSubtitleManager::s_bVisible;
HUDSubtitleManager g_HUDSubtitleManager(120,480,362,362,ZeroColor(0xffffffff), ZeroColor(0xff000000),ZeroColor(0),0);
HUDSubtitleManager g_TopMovieSubtitleManager(50,590,40,40,ZeroColor(0xffffffff),
        ZeroColor(0xff000000),ZeroColor(0x80000000),2);
HUDSubtitleManager g_BottomMovieSubtitleManager(50,590,440,440,ZeroColor(0xffffffff),
        ZeroColor(0xff000000),ZeroColor(0x80000000),0);
HUDSubtitleManager g_BriefingSubtitleManager(50,590,400,400,ZeroColor(0xffffffff),
        ZeroColor(0xff000000),ZeroColor(0x80000000),0);

// Moves an edge five units towards where it shall be.
static void MoveEdge(int &edge, int &desired) {
    const int distance = desired - edge;
    if (std::abs(distance) < 5)
        desired = edge;
    else
        edge += distance > 0 ? 5 : -5;
}

static bool IsSpace(wchar c) {
    return c == ' ' || c == '\t' || c == 0x3000;
}

static wchar *CopyText(const std::u16string &text) {
    auto *copy = new wchar[text.size() + 1];
    std::copy(text.begin(), text.end(), copy);
    copy[text.size()] = 0;
    return copy;
}

CHUDSubtitle::CHUDSubtitle() : time(0.0f), text(nullptr) {
}

CHUDSubtitle::~CHUDSubtitle() {
    delete[] text;
}

HUDSubtitleManager::HUDSubtitleManager(int left, int right, int top, int bottom, ZeroColor color, ZeroColor shadow,
        ZeroColor background, int flags)
    : _DesiredLeft(left), _DesiredRight(right), _DesiredTop(top), _DesiredBottom(bottom), _Left(left), _Right(right),
      _Top(top), _Bottom(bottom), _Color(color), _Shadow(shadow), _Background(background), _Flags(flags), _HeadLine(0),
      _LineCount(0), _pFont(nullptr), _Line(), _pMaterial(nullptr) {
}

void HUDSubtitleManager::SetRectangle(int left, int right, int top, int bottom, bool immediate) {
    if (immediate) {
        _Left = left;
        _Right = right;
        _Top = top;
        _Bottom = bottom;
    }
    _DesiredLeft = left;
    _DesiredRight = right;
    _DesiredTop = top;
    _DesiredBottom = bottom;
}

void HUDSubtitleManager::SetColors(ZeroColor color, ZeroColor shadow, ZeroColor background) {
    _Color = color;
    _Shadow = shadow;
    _Background = background;
}

void HUDSubtitleManager::SetFlags(int flags) {
    _Flags = flags;
}

void HUDSubtitleManager::Cleanup() {
    Clear();
    _pFont = nullptr;
    if (_pMaterial)
        _pMaterial->Release();
    _pMaterial = nullptr;
}

void HUDSubtitleManager::Clear() {
    _HeadLine = 0;
    _LineCount = 0;
    _Queue.RemoveAll();
}

void HUDSubtitleManager::Setup() {
    _pFont = CUIFont::GetFont(CRC("CONSOLE"));
    _pMaterial = ZeroVideo::GetVideo()->CreateMaterial(ZeroMaterialDesc(CRC("Background"), AttribData(0xd0u), 0, nullptr, 0));
    _pMaterial->SetStateGroup(ZeroStateGroup::Create(0xd0, renderStates, nullptr, nullptr, nullptr, nullptr));
}

void HUDSubtitle(CRC actorCRC, const VOLine *line, float duration, CFaction *faction) {
    g_HUDSubtitleManager.AddSubtitle(actorCRC, line, duration, faction);
}

void HUDSubtitleManager::Update(float dt) {
    MoveEdge(_Bottom, _DesiredBottom);
    MoveEdge(_Top, _DesiredTop);
    MoveEdge(_Right, _DesiredRight);
    MoveEdge(_Left, _DesiredLeft);
    for (auto it = _Queue.GetHead(); it;) {
        CHUDSubtitle &subtitle = *it;
        subtitle.time += dt;
        if (subtitle.parts.count == 0) {
            // Gone when none of its lines is on the screen.
            bool shown = false;
            unsigned int index = _HeadLine;
            for (unsigned int i = 0; i < _LineCount && !shown; i++) {
                shown = _Line[index]._Data == &subtitle;
                index = index == 0 ? 14 : index - 1;
            }
            auto *pNode = it.GetNode();
            ++it;
            if (!shown)
                _Queue.Remove(pNode);
            continue;
        }
        if (_LineCount > 3)
            break;
        const SubtitlePart part = subtitle.parts.first->info;
        if (part.time <= subtitle.time) {
            AddSubtitle(subtitle.text + part.index, part.len, part.duration, &subtitle);
            subtitle.parts.Remove(subtitle.parts.first);
        }
        if (subtitle.parts.count > 0)
            break;
        ++it;
    }
    unsigned int index = _HeadLine;
    for (unsigned int i = 0; i < _LineCount; i++) {
        HUDSubtitleLine &line = _Line[index];
        line._Timer += dt;
        if (line._Timer < 0.2f) {
            line._Alpha = std::min(line._Alpha + dt * 5.0f, 1.0f);
        } else if (line._Timer <= line._Duration - 1.0f) {
            line._Alpha = 1.0f;
        } else {
            line._Alpha -= dt;
            if (line._Alpha < 0.0f) {
                line._Alpha = 0.0f;
                _LineCount--;
            }
        }
        index = index == 0 ? 14 : index - 1;
    }
}

void HUDSubtitleManager::Submit() {
    if (!s_bVisible || !_pFont || CReplayManager::Get()._pPlaybackData)
        return;
    const int width = static_cast<int>(ZeroVideo::GetVideo()->_Width), height = static_cast<int>(ZeroVideo::GetVideo()->_Height);
    int lineHeight = _pFont->_header._nHeight;
    if (!(_Flags & SUBTITLE_NOSCALE))
        lineHeight = static_cast<int>(static_cast<float>(lineHeight) * CUIFont::s_FontScale);
    int y = _Flags & SUBTITLE_TOP ? _Top * height / 480 + static_cast<int>(_LineCount) * lineHeight : _Bottom * height / 480;
    if (_Background.a && _LineCount) {
        ZeroRenderDescriptor desc;
        desc.primitive = ZERO_PRIMITIVE_TRIANGLESTRIP;
        desc.format = 0x11;
        desc._Codec = 0x50000;
        desc.vertexCount = 4;
        desc.indexCount = 0;
        ZeroVertexRecord rec;
        desc.Lock(1, rec);
        const float top = static_cast<float>(y - static_cast<int>(_LineCount) * lineHeight), bottom = static_cast<float>(y + 4);
        const float right = static_cast<float>(width);
        rec.AddVertexPos(0.0f, top, 0.5f, 0.5f);
        rec.AddVertexPos(0.0f, bottom, 0.5f, 0.5f);
        rec.AddVertexPos(right, top, 0.5f, 0.5f);
        rec.AddVertexPos(right, bottom, 0.5f, 0.5f);
        for (int i = 0; i < 4; i++)
            rec.AddVertexColor(_Background);
        desc.Unlock();
        ZeroVideo::GetVideo()->Render(desc, _pMaterial);
    }
    unsigned int index = _HeadLine;
    for (unsigned int i = 0; i < _LineCount; i++) {
        const HUDSubtitleLine &line = _Line[index];
        y -= lineHeight;
        ZeroColor color = _Color, shadow = _Shadow;
        color.a = static_cast<unsigned char>(_Color.a * line._Alpha);
        shadow.a = static_cast<unsigned char>(_Shadow.a * line._Alpha);
        if (color.a)
            _pFont->Draw(line._Text, static_cast<float>(line._X_), static_cast<float>(y), color, _Flags & SUBTITLE_NOSCALE ? 0x12 : 2, shadow,
                    line._Len);
        index = index == 0 ? 14 : index - 1;
    }
}

void HUDSubtitleManager::SetVisible(bool bVisible) {
    s_bVisible = bVisible;
}

void HUDSubtitleManager::AddSubtitle(const wchar *text, int len, float duration, CHUDSubtitle *data) {
    if (!s_bVisible)
        return;
    duration = std::max(duration + 1.0f, 2.0f);
    if (!_pFont)
        return;
    const int width = static_cast<int>(ZeroVideo::GetVideo()->_Width);
    const int left = _Left * width / 640, right = _Right * width / 640;
    for (int at = 0; at < len;) {
        int offset = 0, size = 0, lineWidth = 0;
        _pFont->WordWrap(text + at, offset, size, lineWidth, right - left, (_Flags & 1) != 0, len - at);
        const float lineDuration = std::max(
                (static_cast<float>(offset + at) * 0.4f / static_cast<float>(len) + 0.6f) * duration, 2.0f);
        AddTextLine(text + offset + at, size, (right - lineWidth + left) / 2, lineDuration, data);
        at += offset + size;
        if (offset + size <= 0)
            break;
    }
}

// "[Name: text]", cut at the text's own <break>s, else where the lines wrap; the voice's lip data tells when each
// part starts.
void HUDSubtitleManager::AddSubtitle(CRC actorCRC, const VOLine *line, float duration, CFaction *faction) {
    if (!*line->text)
        return;
    CHUDSubtitle &subtitle = _Queue.Append()->info;
    subtitle.time = 0.0f;
    const wchar *actor = LocationGetString(actorCRC);
    const std::u16string name = actor ? actor : u"";
    std::u16string text = u"[";
    if (actorCRC != CRC()) {
        text += name;
        if (LocationCurrLanguage() == LANGUAGE_FRENCH)
            text += u' ';
        text += u": ";
    }
    if (faction) {
        if (const wchar *side = LocationGetString(faction->_crcNativeKey))
            text += side;
        text += u']';
        subtitle.text = CopyText(text);
        subtitle.parts.Append({0, static_cast<int>(text.size()) + 1, 0.0f, duration});
        return;
    }
    size_t start = 0;
    bool bleep = false;
    auto endPart = [&] {
        while (text.size() > start && IsSpace(text.back()))
            text.pop_back();
        text += u']';
    };
    for (const wchar *c = line->text; *c;) {
        if (!str::CompareNoCase(c, u"<break>", 7)) {
            endPart();
            subtitle.parts.Append({static_cast<int>(start), static_cast<int>(text.size() - start), 0.0f, 0.0f});
            c += 7;
            start = text.size();
            text += u'[';
            if (actorCRC != CRC())
                text += name + u": ";
        } else if (!str::CompareNoCase(c, u"<bleep>", 7)) {
            c += 7;
            bleep = true;
        } else if (!str::CompareNoCase(c, u"</bleep>", 8)) {
            c += 8;
            bleep = false;
        } else {
            text += bleep && !g_UIAudioSettings.GetProfanity() ? u'#' : *c;
            c++;
        }
    }
    endPart();
    subtitle.text = CopyText(text);
    if (!_pFont)
        return;
    const int width = static_cast<int>(ZeroVideo::GetVideo()->_Width);
    const int maxWidth = _Right * width / 640 - _Left * width / 640;
    const int len = static_cast<int>(text.size()) + 1;
    for (int at = static_cast<int>(start); at < len;) {
        int offset = 0, size = 0, lineWidth = 0;
        _pFont->WordWrap(subtitle.text + at, offset, size, lineWidth, maxWidth, (_Flags & 1) != 0, len - at);
        subtitle.parts.Append({at, offset + size, 0.0f, 0.0f});
        at += offset + size;
        if (offset + size <= 0)
            break;
    }
    float time = 0.0f;
    auto it = subtitle.parts.GetHead();
    const LipTag *tags = line->GetTags();
    for (int i = 0; i < line->GetTagCount() && it; i++) {
        if (tags[i].type != 0)
            continue;
        (*it).time = time;
        const float end = static_cast<float>(tags[i].time) * 0.01f;
        (*it).duration = end - time;
        time = end;
        ++it;
    }
    for (; it; ++it) {
        const float step = std::max(duration / static_cast<float>(subtitle.parts.count), 2.0f);
        (*it).time = time;
        if (subtitle.parts.count > 2) {
            time += step;
            (*it).duration = step * 3.0f + 1.0f;
        } else {
            (*it).duration = duration + 1.0f;
        }
    }
}

void HUDSubtitleManager::AddTextLine(const wchar *text, int len, int x, float duration, CHUDSubtitle *data) {
    // Not gone before the line above it.
    if (_LineCount)
        duration = std::max(duration, _Line[_HeadLine]._Duration - _Line[_HeadLine]._Timer + 0.1f);
    if (++_HeadLine > 14)
        _HeadLine = 0;
    if (_LineCount < 15)
        _LineCount++;
    HUDSubtitleLine &line = _Line[_HeadLine];
    line._Text = text;
    line._Len = len;
    line._Duration = duration;
    line._Timer = 0.0f;
    line._Alpha = 0.0f;
    line._Data = data;
    line._X_ = x;
}

void HUDSubtitleManager::AddMovieSubtitle(const wchar *line) {
    CHUDSubtitle &subtitle = _Queue.Append()->info;
    subtitle.time = 0.0f;
    std::u16string text;
    bool bleep = false;
    while (*line) {
        if (!str::CompareNoCase(line, u"<bleep>", 7)) {
            line += 7;
            bleep = true;
        } else if (!str::CompareNoCase(line, u"</bleep>", 8)) {
            line += 8;
            bleep = false;
        } else {
            text += bleep && LocationCurrLanguage() == LANGUAGE_ENGLISH && !g_UIAudioSettings._audioOptions._bProfanity ? u'#' : *line;
            line++;
        }
    }
    subtitle.text = CopyText(text);
    subtitle.parts.Append({0, static_cast<int>(text.size()), 0.0f, 100.0f});
}

bool HUDSubtitleManager::GetVisible() {
    return s_bVisible;  // inlined
}

HUDSubtitleManager::~HUDSubtitleManager() {
}

}  // namespace fswth
