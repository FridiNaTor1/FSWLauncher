#pragma once
// The front end's movies (C:/FSW/FSW/UI, `[inferred] after UIMessageBox.cpp`: CVideoManager / CVideoDecoder /
// CVideoObject, SLES_531.14 0x1ec2f8-0x1ed3f0) and their tables in .data:
//   apszVidNameTab 0x4fe180 (21 x {name, PSS file}), anBoltMemTab 0x4fe228 (21 x {IPU member, type, audio member}),
//   aIPU_videoOffsets 0x4fe328 (5 floats).
// CVideoManager::Create 0x1ec410 finds a video by name (InvertCRC of the CRC the UI passes, upper-cased, compared
// with the table); CVideoObject::Load 0x1ec8e8 then plays it:
//   type 0 (PSS): MMI::PlayMovie("cdrom0:\VIDEO\<file>;1", mmivCheckForButton, 0x200) full screen, blocking; for
//     ATTRACT1.PSS the digit is replaced by the language letter (CSettings language: German 'G', French 'F',
//     Spanish 'S', Italian 'I', anything else '1'), so ATTRACT2..4.STREAM all play the language's attract loop.
//   type 1 (IPU): member >= 0: MMI::IPUSTREAM(0x40000, 3, CSettings+0x1019 != 0 -> RGB32) opened on
//     BOLT/MMIVIDEF.BLT group 0, looping when the decoder's flag +0x1c is set (CVideoManager::Create(.., bool once)
//     clears it), drawn as a quad with uv (0,0)-(1,1); member < 0: no stream of its own, the panel shows the IPU
//     material currently playing (g_pIPUmaterial) with v from aIPU_videoOffsets[~member] to that + 1/6. FSW1 (member
//     16, 176 x 768) is six 176 x 128 panels stacked: FSW1..FSW6 are the main menu's six live panels.
//   The sound of an IPU video (audio member >= 0) starts when Play returns frame 1 (CVideoObject::Update 0x1ecbe8),
//   as a 24000 Hz stereo stream (media/vag.h CreateAudioStreamInfoForBOLTMember with flags 4); CVideoObject::Update
//   advances the movie by Play(0.02) per call (one PAL frame; the NTSC executable passes 1 / 60).
#include <cstdint>
#include <string>

namespace fsw {

struct VideoEntry {
    const char* name;   // apszVidNameTab[i].name, upper case ("FSW1.STREAM")
    const char* file;   // apszVidNameTab[i].file ("THQ.PSS", "" for IPU videos)
    int member;         // anBoltMemTab[i][0]: MMIVIDEF group 0 member, or ~panel (aIPU_videoOffsets index), -1 none
    int type;           // anBoltMemTab[i][1]: 0 PSS, 1 IPU
    int audio;          // anBoltMemTab[i][2]: MMIVIDEF group 0 AudioStream member, -1 none
    bool panelReel() const { return type == 1 && member >= 0 && audio < 0; }
};
inline constexpr int kNumVideos = 21;
extern const VideoEntry kVideoTable[kNumVideos];
extern const float kIPUVideoOffsets[5];

// CVideoManager::Create's lookup: index of the video called `name` (case-insensitive), -1 when unknown.
int FindVideo(const char* name);
// CVideoObject::Load's PSS path, as a game path ("cdrom0:\VIDEO\ATTRACTG.PSS;1"), for `settingsLanguage`
// (TLanguage).
std::string VideoPssPath(const VideoEntry& v, int settingsLanguage);
// Basename of the PC release's standalone Bink clip.
std::string SeparateMovieName(const VideoEntry& v);
// The v range of a panel video (member < 0) in the shared IPU texture: [v0, v0 + 1/6].
float VideoPanelV0(const VideoEntry& v);
// The US video archive inserts another movie/audio pair before the shared panel reel.
int VideoStreamMember(const VideoEntry& v, bool usa);

}  // namespace fsw
