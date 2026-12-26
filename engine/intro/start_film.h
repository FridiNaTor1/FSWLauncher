#pragma once
// What both games show when they start: [extras] start_film in their settings
#include <string_view>

namespace fsw {

enum class StartFilm { New, Original, Off };  // the port's own (film.h), the logo films of the installed copy, nothing

constexpr const char* StartFilmName(StartFilm film) {
    return film == StartFilm::Original ? "original" : film == StartFilm::Off ? "off" : "new";
}
constexpr StartFilm StartFilmFrom(std::string_view name) {
    return name == "original" ? StartFilm::Original : name == "off" || name == "0" ? StartFilm::Off : StartFilm::New;
}

}  // namespace fsw
