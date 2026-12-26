#pragma once
// The two kinds of movie on the PS2's discs, played like the others: IPU pictures in a BOLT archive with their sound in
// another member (ipustream.h), and PSS files (pss.h).
#include <filesystem>
#include <memory>

#include "media/movie.h"

namespace fsw::media {
class Ps2Movie : public Movie {
public:
    Ps2Movie();
    ~Ps2Movie() override;
    bool openIpu(const std::filesystem::path& archive, uint32_t film, uint32_t sound);
    bool openPss(const std::filesystem::path& path);
    // Only these rows of every IPU picture (a film that is stored too flat for the screen it fills). A film may be stored in
    // two ways: the pictures before `cut` have others, and the fewer rows are stretched to the height of the more.
    struct Rows { int first, count; };
    bool showRows(Rows rows, int cut = 0, Rows before = {});
    bool next() override;
    bool rewind() override;

private:
    struct Decoder;
    std::unique_ptr<Decoder> m_decoder;
    Rows m_rows{}, m_before{};
    int m_cut = 0;
    void sound(const std::vector<int16_t>& from, int channels, uint32_t rate);
};
}  // namespace fsw::media
