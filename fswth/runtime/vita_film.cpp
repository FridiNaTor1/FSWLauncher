// The films on the Vita: the launcher's copies for the hardware decoder (launcher/core/vita_th.cpp), vita/video/<name>.avc, .h264
// and .pcm; .clean.pcm where the sound without strong language is another one, <name>.<letter> for another language's film.
#ifdef __vita__
#include <algorithm>
#include <cstdio>
#include <string>

#include "fswth/runtime/files.h"
#include "platform/vita_movie.h"

namespace fswth::files {

namespace {

namespace fs = std::filesystem;

class PreparedMovie : public fsw::media::Movie {
public:
    PreparedMovie(fs::path path, fs::path sound) : _Path(std::move(path)), _Sound(std::move(sound)) {}

    bool rewind() override {
        _pFilm.reset();  // its memory first
        _pFilm = std::make_unique<fsw::vita::AvcMovie>();
        if (!_pFilm->open(_Path, _Sound))
            return false;
        width = static_cast<int>(_pFilm->info.width);
        height = static_cast<int>(_pFilm->info.height);
        frames = static_cast<int>(_pFilm->info.frames);
        fps = static_cast<double>(_pFilm->info.rate) / _pFilm->info.scale;
        frame = -1;
        _At = 0;
        return true;
    }
    bool next() override {
        if (!_pFilm->take())
            return false;
        frame++;
        return true;
    }
    const uint8_t *planes() const override { return _pFilm->planes(); }
    size_t samples() const override { return _pFilm->samples; }
    const int16_t *soundAt(size_t from, size_t count) override {
        if (from != _At)
            _pFilm->seekAudio(from);
        _Now.assign(2 * count, 0);
        _pFilm->readAudio(_Now.data(), count);
        _At = from + count;
        return _Now.data();
    }

private:
    fs::path _Path, _Sound;
    std::unique_ptr<fsw::vita::AvcMovie> _pFilm;
    std::vector<int16_t> _Now;
    size_t _At = 0;
};

fs::path PathOf(const char *name, const char *end) {
    std::string stem(name);
    stem.erase(0, stem.find_last_of("\\/") + 1);
    stem.erase(std::min(stem.find_last_of('.'), stem.size()));
    std::ranges::transform(stem, stem.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return DataFolder() / "vita/video" / (stem + end);
}

bool IsThere(const fs::path &path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

}  // namespace

bool HasPreparedMovie(const char *name) {
    return IsThere(PathOf(name, ".avc"));
}

std::unique_ptr<fsw::media::Movie> OpenPreparedMovie(const char *name, bool clean, char language) {
    const char letter = language >= 'A' && language <= 'Z' ? static_cast<char>(language + 32) : language;
    std::string own = {'.', letter};
    if (!IsThere(PathOf(name, (own + ".avc").c_str())))
        own.clear();
    if (own.empty() && !HasPreparedMovie(name)) {
        std::fprintf(stderr, "film %s: not among the prepared ones\n", name);
        return nullptr;
    }
    const fs::path without = PathOf(name, (own + ".clean.pcm").c_str());
    auto movie = std::make_unique<PreparedMovie>(PathOf(name, own.c_str()), clean && IsThere(without) ? without : fs::path());
    if (!movie->rewind())
        return nullptr;
    return movie;
}

}  // namespace fswth::files
#endif
