#pragma once
// The port's start-up film (engine/intro) in place of the logo films. Set as fsw's PlayStartFilm (ui/ui_video.h).
#ifdef __vita__
namespace fsw::gxm { class Display; }
void PlayStartFilm(fsw::gxm::Display& display);  // the game's renderer is done with its pictures
#else
void PlayStartFilm();
#endif
