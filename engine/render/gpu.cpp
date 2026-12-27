#include "render/gpu.h"
#include "once.h"
#include "platform/vita_formats.h"
#include "render/gpu_blend.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <type_traits>
#include <utility>

namespace fsw::gpu {
namespace {
constexpr uint64_t kUnknown = ~0ull;
template <class Slots>
Handle NewSlot(Slots& slots, std::vector<Handle>& free) {
    if (!free.empty()) {
        const Handle h = free.back();
        free.pop_back();
        slots[h] = {};
        return h;
    }
    slots.emplace_back();
    return Handle(slots.size() - 1);
}
}  // namespace

Device& Get() {
    return Once([]() -> auto& { static Device device; return device; });
}

size_t LevelSize(const TextureInfo& info, int level) {
    const size_t w = std::max(info.width >> level, 1), h = std::max(info.height >> level, 1);
    const size_t d = info.shape == Shape::Volume ? std::max(info.depth >> level, 1) : 1;
    switch (info.format) {
    case Format::BC1: return (w + 3) / 4 * ((h + 3) / 4) * 8 * d;
    case Format::BC2:
    case Format::BC3: return (w + 3) / 4 * ((h + 3) / 4) * 16 * d;
    case Format::Film: return w * h * 3 / 2;
    default: return w * h * 4 * d;
    }
}

size_t TextureSize(const TextureInfo& info) {
    size_t bytes = 0;
    for (int level = 0; level < info.levels; ++level) bytes += LevelSize(info, level);
    return bytes * (info.shape == Shape::Cube ? 6 : 1);
}

std::vector<uint8_t> ExpandBlocks(const TextureInfo& info, const uint8_t* in) {
    TextureInfo plain = info;
    plain.format = Format::RGBA8;
    std::vector<uint8_t> out(TextureSize(plain));
    uint8_t* image = out.data();
    const bool bc1 = info.format == Format::BC1;
    for (int face = 0; face < (info.shape == Shape::Cube ? 6 : 1); ++face)
        for (int level = 0; level < info.levels; ++level) {
            const int w = std::max(info.width >> level, 1), h = std::max(info.height >> level, 1);
            const int d = info.shape == Shape::Volume ? std::max(info.depth >> level, 1) : 1;
            for (int z = 0; z < d; ++z, image += size_t(w) * h * 4)
                for (int by = 0; by < h; by += 4)
                    for (int bx = 0; bx < w; bx += 4) {
                        uint8_t alpha[16];
                        std::memset(alpha, 255, sizeof alpha);
                        if (!bc1) {
                            uint64_t bits;
                            std::memcpy(&bits, in, 8);
                            if (info.format == Format::BC2) {
                                for (int i = 0; i < 16; ++i) alpha[i] = uint8_t((bits >> (4 * i) & 15) * 17);
                            } else {
                                int a[8] = {in[0], in[1]};
                                for (int i = 0; i < 6; ++i)
                                    a[2 + i] = a[0] > a[1] ? ((6 - i) * a[0] + (1 + i) * a[1]) / 7
                                               : i < 4 ? ((4 - i) * a[0] + (1 + i) * a[1]) / 5 : i == 4 ? 0 : 255;
                                for (int i = 0; i < 16; ++i) alpha[i] = uint8_t(a[bits >> (16 + 3 * i) & 7]);
                            }
                            in += 8;
                        }
                        uint16_t ends[2];
                        uint32_t bits;
                        std::memcpy(ends, in, 4), std::memcpy(&bits, in + 4, 4);
                        in += 8;
                        int c[4][3];
                        for (int e = 0; e < 2; ++e) {
                            const int r = ends[e] >> 11, g = ends[e] >> 5 & 63, b = ends[e] & 31;
                            c[e][0] = r << 3 | r >> 2, c[e][1] = g << 2 | g >> 4, c[e][2] = b << 3 | b >> 2;
                        }
                        const bool four = !bc1 || ends[0] > ends[1];
                        for (int k = 0; k < 3; ++k) {
                            c[2][k] = four ? (2 * c[0][k] + c[1][k]) / 3 : (c[0][k] + c[1][k]) / 2;
                            c[3][k] = four ? (c[0][k] + 2 * c[1][k]) / 3 : 0;
                        }
                        for (int i = 0; i < 16; ++i) {
                            const int x = bx + (i & 3), y = by + (i >> 2), n = int(bits >> (2 * i) & 3);
                            if (x >= w || y >= h) continue;
                            uint8_t* p = image + (size_t(y) * w + x) * 4;
                            for (int k = 0; k < 3; ++k) p[k] = uint8_t(c[n][k]);
                            p[3] = !four && n == 3 ? 0 : alpha[i];
                        }
                    }
        }
    return out;
}

Sampler Sampler::FromKey(uint32_t key) {
    Sampler s;
    s.u = Address(key & 3), s.v = Address(key >> 2 & 3), s.w = Address(key >> 4 & 3);
    s.minify = Filter(key >> 6 & 3), s.magnify = Filter(key >> 8 & 3), s.mip = Filter(key >> 10 & 3);
    s.anisotropy = uint8_t(key >> 12 & 31), s.firstLevel = uint8_t(key >> 17 & 15), s.whiteBorder = uint8_t(key >> 21 & 1);
    s.lodBias = int8_t(uint8_t(key >> 22));
    return s;
}

void Frame::Reset() {
    commands.clear(), draws.clear(), kept.clear(), uniforms.clear(), vertices.clear(), moving.clear(), ids.clear(), anchors.clear(), held.clear();
    present = 0, cut = apart = false;
}

Handle Device::NewTexture(const TextureInfo& info, const void* pixels, size_t bytes, std::string name) {
    const Handle h = NewSlot(textures_, freeTextures_);
    TextureSlot& t = textures_[h];
    t.info = info, t.name = std::move(name), t.alive = t.dirty = true, t.pixels.again = false;
    if (pixels) t.pixels.assign(static_cast<const uint8_t*>(pixels), static_cast<const uint8_t*>(pixels) + bytes);
    dirtyTextures_.push_back(h);
    return h;
}

Handle Device::CreateTexture(const TextureInfo& info, const void* pixels, std::string name) {
    const Making making(*this);
    return NewTexture(info, pixels, TextureSize(info), std::move(name));
}

Handle Device::CreateNative(const TextureInfo& info, const vita::Texture& head, const void* texels) {
    const Making making(*this);
    const Handle h = NewTexture(info, texels, head.bytes(), {});
    textures_[h].native = std::make_shared<const vita::Texture>(head);
    return h;
}

void Device::UpdateTexture(Handle texture, const void* pixels) {
    const Making making(*this);
    TextureSlot& t = textures_[texture];
    t.pixels.assign(static_cast<const uint8_t*>(pixels), static_cast<const uint8_t*>(pixels) + TextureSize(t.info));
    t.pixels.again = true;
    t.native = nullptr;
    if (!t.dirty) dirtyTextures_.push_back(texture);
    t.dirty = true;
}

TextureInfo Device::Info(Handle texture) const {
    const Making making(*this);
    return textures_[texture < textures_.size() ? texture : 0].info;
}

Handle Device::CreateBuffer(const void* data, size_t bytes, bool indices) {
    const Making making(*this);
    const Handle h = NewSlot(buffers_, freeBuffers_);
    BufferSlot& b = buffers_[h];
    b.bytes = bytes, b.indices = indices, b.alive = b.dirty = true, b.data.again = false;
    b.data.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + bytes);
    dirtyBuffers_.push_back(h);
    return h;
}

void Device::UpdateBuffer(Handle buffer, const void* data, size_t bytes) {
    const Making making(*this);
    BufferSlot& b = buffers_[buffer];
    b.data.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + std::min(bytes, b.bytes));
    b.data.again = true;
    if (!b.dirty) dirtyBuffers_.push_back(buffer);
    b.dirty = true;
}

Handle Device::CreateProgram(ProgramInfo info) {
    const Making making(*this);
    programs_.push_back(std::move(info));
    return Handle(programs_.size() - 1);
}

uint16_t Device::Layout(const VertexLayout& layout) {
    const Making making(*this);
    const auto it = std::find(layouts_.begin() + 1, layouts_.end(), layout);
    if (it != layouts_.end()) return uint16_t(it - layouts_.begin());
    layouts_.push_back(layout);
    return uint16_t(layouts_.size() - 1);
}

void Device::DestroyTexture(Handle h) {
    const Making making(*this);
    if (!h || h >= textures_.size() || !textures_[h].alive) return;
    textures_[h].alive = false;
    textures_[h].pixels.GiveBack();
    deadTextures_.push_back(h);
}

void Device::DestroyBuffer(Handle h) {
    const Making making(*this);
    if (!h || h >= buffers_.size() || !buffers_[h].alive) return;
    buffers_[h].alive = false;
    buffers_[h].data.GiveBack();
    deadBuffers_.push_back(h);
}

void Device::DestroyBufferLater(Handle h) {
    const Making making(*this);
    dyingBuffers_.push_back(h);
}

void Device::Begin() {
    for (Handle h : std::exchange(dyingBuffers_, {})) DestroyBuffer(h);
    recording_->Reset();
    recording_->number = ++frame_;
    if (forgetAt_ && frame_ >= forgetAt_) {
        tables_.setups.resize(1), tables_.sources.resize(1), tables_.constants.clear();
        setupsByHash_.clear(), sourcesByHash_.clear(), constantsByHash_.clear();
        ++tables_.generation;
        forgetAt_ = 0;
    }
}

void Device::SetTarget(Handle colour, Handle depth) {
    Command c{Command::SetTarget};
    c.colour = colour, c.depth = depth;
    Recording().commands.push_back(c);
}

void Device::SetViewport(const Rect& rect, const Rect& part) {
    Command c{Command::Viewport};
    c.rect = rect, c.source = part;
    Recording().commands.push_back(c);
}

void Device::Clear(uint8_t mask, uint32_t colour, float depth, uint8_t stencil, const Rect& rect) {
    Command c{Command::Clear};
    c.mask = mask, c.clearColour = colour, c.clearDepth = depth, c.stencil = stencil, c.rect = rect;
    Recording().commands.push_back(c);
}

void Device::Copy(Handle from, Handle to, const Rect& source, const Rect& destination, bool sharp, bool samples) {
    Command c{Command::Copy};
    c.colour = from, c.depth = to, c.source = source, c.rect = destination, c.sharp = sharp, c.samples = samples;
    Recording().commands.push_back(c);
}

uint32_t Device::Uniform(const void* data, size_t bytes) {
    Bytes& u = Recording().uniforms;
    const size_t at = (u.size() + uniformAlignment_ - 1) / uniformAlignment_ * uniformAlignment_;
    u.resize(at + bytes);
    std::memcpy(u.data() + at, data, bytes);
    return uint32_t(at);
}

uint8_t* Device::Vertices(size_t bytes, size_t stride, uint32_t& offset) {
    Bytes& v = Recording().vertices;
    stride = std::max<size_t>(stride, 4);
    const size_t at = (v.size() + stride - 1) / stride * stride;
    v.resize(at + bytes);
    offset = uint32_t(at);
    return v.data() + at;
}

// A mistake where the draw was made: named, each kind once
uint32_t Device::WholeOnly(Handle program, Topology topology, uint32_t corners) {
    const uint32_t whole = Whole(topology, corners);
    if (whole == corners) return whole;
    const Making making(*this);
    if (halves_.size() < 100 && halves_.emplace(program, topology, corners).second) {
        constexpr const char* kinds[] = {"points", "lines", "a strip of lines", "triangles", "a strip", "a fan", "quads"};
        std::fprintf(stderr, "gpu: half a primitive left out: %s of %u corners, program %s, picture %llu\n", kinds[size_t(topology)], corners,
                     program < programs_.size() ? programs_[program].name.c_str() : "?", static_cast<unsigned long long>(frame_));
    }
    return whole;
}

void Device::Add(const Draw& draw) {
    if (!draw.count || !draw.program) return;
#ifndef __vita__  // there the backend does it: its thread has more time than the game's
    if (const uint32_t whole = WholeOnly(draw.program, draw.state.topology, draw.count); whole != draw.count) {
        Draw cut = draw;
        cut.count = whole;
        return Add(cut);
    }
#endif
    Frame& f = Recording();
    // The next triangles of the draw before, set up the same way: one draw
    if (!following_ && !f.commands.empty() && f.commands.back().kind == Command::DrawIndexed && draw.indices &&
        draw.state.topology == Topology::Triangles) {
        Draw& last = f.draws.back();
        Draw next = draw;
        next.first = last.first, next.count = last.count;
        if (last.first + last.count == draw.first && last.count % 3 == 0 && next == last) {
            last.count += draw.count;
            return;
        }
    }
    Command c{Command::DrawIndexed};
    c.index = uint32_t(f.draws.size());
    f.draws.push_back(draw);
    f.commands.push_back(c);
}

namespace {
using ByHash = std::unordered_multimap<uint32_t, uint32_t>;
uint32_t HashOf(const void* data, size_t bytes) {
    uint32_t hash = 0;
    for (size_t i = 0; i < bytes; i += 4) {
        uint32_t word;
        std::memcpy(&word, static_cast<const uint8_t*>(data) + i, 4);
        hash = std::rotl(hash ^ word, 13) * 0x9e3779b1;
    }
    return hash ^ hash >> 15;
}
// The number of a thing: that of an equal one, or a new one
template <class T>
uint16_t NumberOf(const T& thing, std::vector<T>& things, ByHash& byHash) {
    static_assert(sizeof(T) % 4 == 0 && std::is_trivially_copyable_v<T>);
    const uint32_t hash = HashOf(&thing, sizeof thing);
    const auto [from, to] = byHash.equal_range(hash);
    for (auto i = from; i != to; ++i) if (things[i->second] == thing) return uint16_t(i->second);
    if (things.size() > 0xffff) return 0;
    things.push_back(thing);
    return uint16_t(byHash.emplace(hash, uint32_t(things.size() - 1))->second);
}
}  // namespace

bool Device::CanKeep() const {
    const Making making(*this);
    return !forgetAt_;
}

uint16_t Device::Keep(const Setup& setup) {
    const Making making(*this);
    return forgetAt_ ? 0 : NumberOf(setup, tables_.setups, setupsByHash_);
}

uint16_t Device::Keep(const Source& source) {
    const Making making(*this);
    return forgetAt_ ? 0 : NumberOf(source, tables_.sources, sourcesByHash_);
}

bool Device::HasOwnTexture(uint16_t setup) const {
    const Making making(*this);
    return tables_.setups[setup].own >= 0;
}

Setup Device::GetSetup(uint16_t setup) const {
    const Making making(*this);
    return tables_.setups[setup];
}

ProgramInfo Device::GetProgram(Handle program) const {
    const Making making(*this);
    return programs_[program];
}

void Device::GetKept(uint32_t uniform, void* data, size_t bytes) const {
    const Making making(*this);
    std::memcpy(data, tables_.constants.data() + (uniform & ~kLasting), bytes);
}

uint32_t Device::KeepUniform(const void* data, size_t bytes) {
    const Making making(*this);
    if (forgetAt_) return 0;
    Bytes& all = tables_.constants;
    const uint32_t hash = HashOf(data, bytes);
    const auto [from, to] = constantsByHash_.equal_range(hash);
    for (auto i = from; i != to; ++i)
        if (i->second + bytes <= all.size() && !std::memcmp(all.data() + i->second, data, bytes)) return i->second | kLasting;
    const size_t at = (all.size() + uniformAlignment_ - 1) / uniformAlignment_ * uniformAlignment_;
    if (at + bytes > kLastingBytes) return 0;
    all.resize(at + bytes);
    std::memcpy(all.data() + at, data, bytes);
    return constantsByHash_.emplace(hash, uint32_t(at))->second | kLasting;
}

void Device::ForgetKept() {
    const Making making(*this);
    // The frames on their way still have them: the one shown, and those the graphics chip draws
    if (!forgetAt_) forgetAt_ = frame_ + 5;
}

void Device::Add(const KeptDraw& draw, bool joins) {
#ifndef __vita__
    const auto [program, topology] = [&] {
        const Making making(*this);  // the other thread may be keeping one more
        const Setup& s = tables_.setups[draw.setup];
        return std::pair(s.program, s.state.topology);
    }();
    if (const uint32_t whole = WholeOnly(program, topology, draw.count); whole != draw.count) {
        KeptDraw cut = draw;
        cut.count = whole;
        if (whole) Add(cut, joins);
        return;
    }
#endif
    Frame& f = Recording();
    if (f.commands.empty() || f.commands.back().kind != Command::DrawKept) {
        Command c{Command::DrawKept};
        c.index = uint32_t(f.kept.size());
        f.commands.push_back(c);
    } else if (KeptDraw& last = f.kept.back(); joins && last.first + last.count == draw.first && last.setup == draw.setup &&
               last.source == draw.source && last.uniform == draw.uniform && last.texture == draw.texture && last.count % 3 == 0) {
        last.count += draw.count;
        return;
    }
    f.kept.push_back(draw);
    ++f.commands.back().count;
}

void Device::Split() {
    Frame& f = *recording_;
    f.Join();  // a picture before this one, that nobody was shown
    if (!f.beside) f.beside = std::make_unique<Frame>();
    f.beside->Reset();
    f.apart = split_ = true, f.alignment = uint32_t(uniformAlignment_);
    f.commands.push_back({Command::Turn});
}

void Device::BeginUnseen() {
    Frame& f = *recording_;
    f.Join();  // a picture before this one, that nobody was shown
    if (!f.beside) f.beside = std::make_unique<Frame>();
    f.beside->Reset();
}

void Device::EndUnseen() { recording_->beside->Reset(); }

void Device::NextTurn() { Recording().commands.push_back({Command::Turn}); }

void Device::Join() { split_ = false; }

void Frame::Join() {
    if (!std::exchange(apart, false)) return;
    Frame &f = *this, &s = *beside;
    const auto append = [](Bytes& all, const Bytes& more, size_t unit) {
        const size_t at = (all.size() + unit - 1) / unit * unit;
        if (more.empty()) return uint32_t(at);
        all.resize(at + more.size());
        std::memcpy(all.data() + at, more.data(), more.size());
        return uint32_t(at);
    };
    // The places of the second one are behind those of the first one from now on
    const uint32_t constants = append(f.uniforms, s.uniforms, alignment), corners = append(f.vertices, s.vertices, 16);
    const uint32_t draws = uint32_t(f.draws.size()), kept = uint32_t(f.kept.size());
    const auto move = [constants](auto& draw) {
        for (uint32_t& at : draw.uniform)
            if (!(at & kLasting)) at += constants;
    };
    for (Draw& draw : s.draws) {
        move(draw);
        for (size_t i = 0; i < draw.vertices.size(); ++i)
            if (draw.vertices[i] == kStream) draw.vertexOffset[i] += corners;
        if (draw.indices == kStream) draw.first += corners / 2;
        f.draws.push_back(draw);
    }
    f.kept.resize(kept + s.kept.size());
    KeptDraw* to = f.kept.data() + kept;
    for (const KeptDraw& draw : s.kept) {
        *to = draw;
        move(*to++);
    }
    // And its turns before those of the first one
    joined.clear();
    Command target{Command::SetTarget}, view{Command::Viewport};  // what is set at the end of `joined`
    bool any = false;
    const auto same = [](const Command& a, const Command& b) { return a.colour == b.colour && a.depth == b.depth && a.rect == b.rect && a.source == b.source; };
    const auto turn = [&](const std::vector<Command>& from, size_t& i, uint32_t firstDraw, uint32_t firstKept) {
        bool set = false;  // a target in this turn
        for (; i < from.size() && from[i].kind != Command::Turn; ++i) {
            Command c = from[i];
            if (c.kind == Command::SetTarget) {
                const bool part = i + 1 < from.size() && from[i + 1].kind == Command::Viewport;
                const Command next = part ? from[i + 1] : Command{Command::Viewport};
                const bool again = any && !set && same(c, target) && same(next, view);
                any = set = true;
                target = c, view = next;
                if (again) {
                    i += part;
                    continue;
                }
            } else if (c.kind == Command::Viewport) {
                view = c;
            } else if (c.kind == Command::DrawIndexed) {
                c.index += firstDraw;
            } else if (c.kind == Command::DrawKept) {
                c.index += firstKept;
                if (Command* last = joined.empty() ? nullptr : &joined.back(); last && last->kind == Command::DrawKept && last->index + last->count == c.index) {
                    last->count += c.count;
                    continue;
                }
            }
            joined.push_back(c);
        }
        ++i;
    };
    size_t first = 0, second = 0;
    turn(f.commands, first, 0, 0);  // what came before the split
    while (first < f.commands.size() || second < s.commands.size()) {
        turn(s.commands, second, draws, kept);
        turn(f.commands, first, 0, 0);
    }
    std::swap(f.commands, joined);
}

void Device::BeginQuery(uint32_t number) {
    if (number >= queries_.size()) queries_.resize(number + 1, kUnknown);
    Command c{Command::BeginQuery};
    c.index = number;
    recording_->commands.push_back(c);
}

void Device::EndQuery(uint32_t number) {
    Command c{Command::EndQuery};
    c.index = number;
    recording_->commands.push_back(c);
}

bool Device::QueryResult(uint32_t number, uint64_t& samples) const {
    if (number >= queries_.size() || queries_[number] == kUnknown) return false;
    samples = queries_[number];
    return true;
}

void Device::SetQueryResult(uint32_t number, uint64_t samples) {
    if (number < queries_.size()) queries_[number] = samples;
}

void Device::End(Handle present) {
    recording_->present = present;
    if (!joinsLater_) recording_->Join();
    // (what was shown becomes the older one, and the oldest is written over)
    std::swap(older_, shown_);
    std::swap(shown_, recording_);
    prepared_ = false;
}

Stats Device::LastStats() const {
    Stats s;
    const auto add = [&s](const State& state, uint32_t count) {
        ++s.draws;
        s.triangles += state.topology == Topology::Triangles ? count / 3 : state.topology == Topology::Quads ? count / 2
                       : state.topology >= Topology::Strip && count > 2 ? count - 2 : 0;
    };
    for (const Command& c : shown_->commands) {
        s.targets += c.kind == Command::SetTarget;
        s.copies += c.kind == Command::Copy;
    }
    for (const Draw& d : shown_->draws) add(d.state, d.count);
    for (const KeptDraw& d : shown_->kept) add(tables_.setups[d.setup].state, d.count);
    s.uniformBytes = shown_->uniforms.size(), s.vertexBytes = shown_->vertices.size();
    return s;
}

uint32_t Device::FollowIds(const uint64_t* ids, size_t count) {
    if (!following_) return Moving::kNoIds;
    const size_t at = recording_->ids.size();
    recording_->ids.insert(recording_->ids.end(), ids, ids + count);
    return uint32_t(at);
}

void Device::BlendInto(uint8_t* uniforms, uint8_t* vertices) {
    if (!following_) return;
    if (fraction_ < 1) {
        if (!blend_) blend_ = std::make_shared<Blend>();
        // The older frame was the one just before, not one from another time
        if (!prepared_) blend_->Prepare(older_->number + 1 == shown_->number ? older_.get() : nullptr, *shown_, layouts_);
        prepared_ = true;
        blend_->Apply(fraction_, uniforms, vertices);
    }
    if (late_) Blend::Late(*shown_, moved_, uniforms, vertices);
    showsCursor_ = (hand_.cursor || hand_.aim) && Blend::Hold(*shown_, hand_, uniforms, cursor_);
}

void Device::SetLate(const float* moved) {
    late_ = moved != nullptr;
    if (moved) std::copy_n(moved, 12, moved_);
}

bool Device::ShownCursor(float (&place)[3]) const {
    std::copy_n(cursor_, 3, place);
    return showsCursor_;
}

size_t Device::BlendCount() const { return blend_ ? blend_->Count() : 0; }

std::vector<Handle> Device::TakeDirtyTextures() { return std::exchange(dirtyTextures_, {}); }
std::vector<Handle> Device::TakeDirtyBuffers() { return std::exchange(dirtyBuffers_, {}); }

std::vector<Handle> Device::TakeDeadTextures() {
    freeTextures_.insert(freeTextures_.end(), deadTextures_.begin(), deadTextures_.end());
    return std::exchange(deadTextures_, {});
}

std::vector<Handle> Device::TakeDeadBuffers() {
    freeBuffers_.insert(freeBuffers_.end(), deadBuffers_.begin(), deadBuffers_.end());
    return std::exchange(deadBuffers_, {});
}

void Device::Reset() {
    const uint32_t generation = tables_.generation + 1;
    *this = Device();
    tables_.generation = generation;
}

}  // namespace fsw::gpu
