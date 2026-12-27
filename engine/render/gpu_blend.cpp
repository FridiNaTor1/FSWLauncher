#include "render/gpu_blend.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fsw::gpu {
namespace {

float Mix(float a, float b, float t) { return b + (a - b) * (1 - t); }  // b where they are equal

struct V3 { float x, y, z; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float f) { return {a.x * f, a.y * f, a.z * f}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Length(V3 a) { return std::sqrt(Dot(a, a)); }

// A turn that is the same for all vectors: the one from the axes a to the axes b (both of length 1 and at right angles,
// of the same hand), or a part of it
struct Turn {
    V3 axis{1, 0, 0};
    float angle = 0;
    Turn(const V3* a, const V3* b) {
        // R = sum of b_i * a_i^T: its trace and its skew part
        const float cosine = std::clamp((Dot(a[0], b[0]) + Dot(a[1], b[1]) + Dot(a[2], b[2]) - 1) * 0.5f, -1.0f, 1.0f);
        const V3 skew = (Cross(a[0], b[0]) + Cross(a[1], b[1]) + Cross(a[2], b[2])) * 0.5f;
        const float sine = Length(skew);
        angle = std::atan2(sine, cosine);
        if (sine > 1e-6f) axis = skew * (1 / sine);
        else angle = 0;  // none, or half a turn: about which axis can't be told
    }
    V3 Apply(V3 v, float t) const {
        const float c = std::cos(angle * t), s = std::sin(angle * t);
        return v * c + Cross(axis, v) * s + axis * (Dot(axis, v) * (1 - c));
    }
};

// Axes at right angles? Then their lengths and directions.
bool Split(const V3* m, V3* axis, float* length) {
    for (int i = 0; i < 3; ++i) {
        length[i] = Length(m[i]);
        if (!(length[i] > 1e-6f)) return false;
        axis[i] = m[i] * (1 / length[i]);
    }
    return std::fabs(Dot(axis[0], axis[1])) < 0.01f && std::fabs(Dot(axis[1], axis[2])) < 0.01f &&
           std::fabs(Dot(axis[0], axis[2])) < 0.01f;
}
bool RightHanded(const V3* axis) { return Dot(Cross(axis[0], axis[1]), axis[2]) > 0; }

float Read(const uint8_t* p) { float f; std::memcpy(&f, p, sizeof f); return f; }

int Components(Attribute a) {
    switch (a) {
    case Attribute::Float1: return 1;
    case Attribute::Float2: case Attribute::Snorm16x2: return 2;
    case Attribute::Float3: return 3;
    default: return 4;
    }
}

// Goes round at 1: 0.98 -> 0.01 is a step forwards
float MixTurning(float a, float b, float t) {
    float d = b - a;
    if (std::fabs(d) > 0.5f && std::fabs(a) <= 1 && std::fabs(b) <= 1 && a * b >= 0) d -= std::round(d);
    return b - d * (1 - t);
}

}  // namespace

void Blend::Rigid(const float* a, const float* b, float t, float* out) {
    const V3 ma[3] = {{a[0], a[4], a[8]}, {a[1], a[5], a[9]}, {a[2], a[6], a[10]}};
    const V3 mb[3] = {{b[0], b[4], b[8]}, {b[1], b[5], b[9]}, {b[2], b[6], b[10]}};
    V3 axisA[3], axisB[3];
    float sizeA[3], sizeB[3];
    for (int i = 0; i < 12; ++i) out[i] = Mix(a[i], b[i], t);
    if (!Split(ma, axisA, sizeA) || !Split(mb, axisB, sizeB) || RightHanded(axisA) != RightHanded(axisB)) return;
    const Turn turn(axisA, axisB);
    if (turn.angle < 0.01f) return;  // the straight way is the same to 1 / 80000
    for (int i = 0; i < 3; ++i) {
        const V3 v = turn.Apply(axisA[i], t) * Mix(sizeA[i], sizeB[i], t);
        out[i] = v.x, out[4 + i] = v.y, out[8 + i] = v.z;
    }
}

void Blend::View(const float* a, const float* b, float t, float* out) {
    for (int i = 0; i < 20; ++i) out[i] = Mix(a[i], b[i], t);
    // The screen's own view stands still (its eye is the game camera's all the same) and has to stay what it is to the
    // last bit: its pictures lie on the near plane
    if (!std::memcmp(a, b, 16 * sizeof(float))) return;
    // The camera's axes: ahead is the fourth row, right and up are what is left of the first two beside it
    const auto split = [](const float* m, V3* axis) {
        const auto row = [m](int i) { return V3{m[i * 4], m[i * 4 + 1], m[i * 4 + 2]}; };
        const float ahead = Length(row(3));
        if (!(ahead > 1e-6f)) return false;  // no perspective
        axis[0] = row(3) * (1 / ahead);
        for (int i = 1; i < 3; ++i) {
            V3 v = row(i - 1) - axis[0] * Dot(row(i - 1), axis[0]);
            if (i == 2) v = v - axis[1] * Dot(v, axis[1]);
            const float length = Length(v);
            if (!(length > 1e-6f)) return false;
            axis[i] = v * (1 / length);
        }
        return true;
    };
    V3 axisA[3], axisB[3], axis[3];
    if (!split(a, axisA) || !split(b, axisB) || RightHanded(axisA) != RightHanded(axisB)) return;
    const Turn turn(axisA, axisB);
    for (int i = 0; i < 3; ++i) axis[i] = turn.Apply(axisA[i], t);
    const V3 eyeA{a[16], a[17], a[18]}, eyeB{b[16], b[17], b[18]}, eye{out[16], out[17], out[18]};
    for (int r = 0; r < 4; ++r) {
        const V3 rowA{a[r * 4], a[r * 4 + 1], a[r * 4 + 2]}, rowB{b[r * 4], b[r * 4 + 1], b[r * 4 + 2]};
        V3 row{0, 0, 0};
        for (int i = 0; i < 3; ++i) row = row + axis[i] * Mix(Dot(rowA, axisA[i]), Dot(rowB, axisB[i]), t);
        const float rest = Mix(a[r * 4 + 3] + Dot(rowA, eyeA), b[r * 4 + 3] + Dot(rowB, eyeB), t);
        out[r * 4] = row.x, out[r * 4 + 1] = row.y, out[r * 4 + 2] = row.z, out[r * 4 + 3] = rest - Dot(row, eye);
    }
}

// The same data on both sides needs nothing; a jump is left as it is
void Blend::Match(const Moving& a, const Moving& b, uint64_t name, const Frame& older, const Frame& newer) {
    const bool vertices = b.kind == Moving::Vertices;
    const Bytes&from = vertices ? older.vertices : older.uniforms, &to = vertices ? newer.vertices : newer.uniforms;
    Job j{b.kind, b.inputs, b.group, b.layout, b.stride, a.at, b.at, b.bytes, b.limit};
    if (a.bytes != b.bytes || a.layout != b.layout || !std::memcmp(from.data() + a.at, to.data() + b.at, b.bytes)) return;
    if (b.kind != Moving::View && b.kind != Moving::Values) {
        // By the first point or the first matrix' place. (A bone's matrix takes the mesh at rest to its place: turning
        // alone moves its last column too, but by less than the man is tall.)
        const uint8_t *p = from.data() + a.at, *q = to.data() + b.at;
        const int first = vertices ? 0 : 12, stride = vertices ? 4 : 16;
        float way = 0;
        for (int i = 0; i < 3; ++i) {
            const float d = Read(q + i * stride + first) - Read(p + i * stride + first);
            way += d * d;
        }
        way = std::sqrt(way);
        if (!(way <= b.limit)) return;
        if (way > 0) ways_[name] = way;
        if (way > b.leap) {
            const auto before = waysBefore_.find(name);
            if (before == waysBefore_.end() || way > before->second * 3) return;
        }
    }
    jobs_.push_back(j);
}

// Things of a kind that come and go (particles) are found by their own numbers, wherever they stand in the stream
void Blend::MatchElements(const Frame& older, const Frame& newer) {
    struct Place { uint32_t at, size; uint16_t layout; };
    std::unordered_map<uint64_t, Place> places;
    const auto each = [](const Frame& f, auto&& go) {
        for (const Moving& m : f.moving) {
            const uint32_t size = uint32_t(m.stride) * m.group;
            if (m.kind == Moving::Vertices && m.ids != Moving::kNoIds)
                for (uint32_t i = 0; i < m.bytes / size; ++i) go(m, f.ids[m.ids + i] ^ m.key, m.at + i * size, size);
        }
    };
    each(older, [&](const Moving& m, uint64_t id, uint32_t at, uint32_t size) { places.emplace(id, Place{at, size, m.layout}); });
    if (places.empty()) return;
    each(newer, [&](const Moving& m, uint64_t id, uint32_t at, uint32_t size) {
        const auto it = places.find(id);
        if (it == places.end() || it->second.size != size || it->second.layout != m.layout) return;
        const uint32_t from = it->second.at;
        // Neighbours that stayed neighbours are one piece
        if (!jobs_.empty() && jobs_.back().kind == Moving::Vertices && jobs_.back().layout == m.layout &&
            jobs_.back().from + jobs_.back().bytes == from && jobs_.back().to + jobs_.back().bytes == at)
            jobs_.back().bytes += size;
        else
            jobs_.push_back({m.kind, m.inputs, m.group, m.layout, m.stride, from, at, size, m.limit});
    });
    for (const Moving& m : newer.moving) {
        if (m.kind != Moving::Vertices || m.ids == Moving::kNoIds || !m.grows) continue;
        const uint32_t size = uint32_t(m.stride) * m.group, count = m.bytes / size;
        for (uint32_t i = 0; i < count; ++i) {
            const auto it = places.find(newer.ids[m.ids + i] ^ m.key);
            if (it == places.end() || it->second.size != size || it->second.layout != m.layout) continue;
            if (i) growths_.push_back({m.layout, m.stride, m.group, i, m.at, it->second.at, m.limit});
            break;
        }
    }
}

void Blend::Prepare(const Frame* older, const Frame& newer, const std::vector<VertexLayout>& layouts) {
    jobs_.clear(), growths_.clear();
    waysBefore_.swap(ways_), ways_.clear();
    older_ = older, newer_ = &newer, layouts_ = &layouts;
    if (!older || newer.cut) return;
    // By key, in the order they came. An object drawn in several passes stands there with the same data each time:
    // only different ones count.
    struct Places { std::vector<uint32_t> places; };
    const auto collect = [](const Frame& f, std::unordered_map<uint64_t, Places>& map) {
        map.reserve(f.moving.size());
        for (uint32_t i = 0; i < f.moving.size(); ++i) {
            const Moving& m = f.moving[i];
            if (m.ids != Moving::kNoIds) continue;
            auto& list = map[m.key].places;
            const Bytes& data = m.kind == Moving::Vertices ? f.vertices : f.uniforms;
            const auto same = [&](uint32_t k) {
                const Moving& o = f.moving[k];
                return o.bytes == m.bytes && (o.at == m.at || !std::memcmp(data.data() + o.at, data.data() + m.at, m.bytes));
            };
            if (std::none_of(list.begin(), list.end(), same)) list.push_back(i);
        }
    };
    std::unordered_map<uint64_t, Places> before, now;
    collect(*older, before), collect(newer, now);
    // What stands still finds itself; the rest goes by the order, if there are as many of it
    for (auto& [key, places] : now) {
        const auto old = before.find(key);
        if (old == before.end()) continue;
        std::vector<uint32_t>&a = old->second.places, &b = places.places;
        std::erase_if(b, [&](uint32_t i) {
            const Moving& m = newer.moving[i];
            const bool vertices = m.kind == Moving::Vertices;
            const auto it = std::find_if(a.begin(), a.end(), [&](uint32_t k) {
                const Moving& o = older->moving[k];
                return o.bytes == m.bytes && !std::memcmp((vertices ? older->vertices : older->uniforms).data() + o.at,
                                                          (vertices ? newer.vertices : newer.uniforms).data() + m.at, m.bytes);
            });
            if (it == a.end()) return false;
            a.erase(it);
            return true;
        });
    }
    for (uint32_t i = 0; i < newer.moving.size(); ++i) {
        const Moving& m = newer.moving[i];
        if (m.ids != Moving::kNoIds) continue;
        const auto old = before.find(m.key);
        if (old == before.end()) continue;
        const std::vector<uint32_t>&a = old->second.places, &b = now[m.key].places;
        // One more or one less, and it is not known which. Values say nothing about whose they are: only a single one
        // has no choice.
        if (a.size() != b.size() || (m.kind == Moving::Values && a.size() > 1)) continue;
        const Bytes& data = m.kind == Moving::Vertices ? newer.vertices : newer.uniforms;
        size_t n = 0;
        while (n < b.size() && newer.moving[b[n]].at != m.at &&
               (newer.moving[b[n]].bytes != m.bytes || std::memcmp(data.data() + newer.moving[b[n]].at, data.data() + m.at, m.bytes)))
            ++n;
        if (n < b.size()) Match(older->moving[a[n]], m, m.key + n, *older, newer);
    }
    MatchElements(*older, newer);
}

void Blend::Vertices(const Job& j, float t, uint8_t* out) const {
    const VertexLayout& layout = (*layouts_)[j.layout];
    const uint8_t *a = older_->vertices.data() + j.from, *b = newer_->vertices.data() + j.to;
    const VertexLayout::Input* inputs[16];
    const VertexLayout::Input* place = nullptr;
    int count = 0;
    for (int i = 0; i < layout.count; ++i) {
        const VertexLayout::Input& in = layout.input[size_t(i)];
        if (in.stream || in.location > 7 || !(j.inputs >> in.location & 1)) continue;
        if (!in.location) place = &in;
        inputs[count++] = &in;
    }
    for (uint32_t v = 0; v + j.stride <= j.bytes; v += j.stride) {
        const uint8_t *p = a + v, *q = b + v;
        if (place) {
            float far = 0;
            for (int k = 0; k < std::min(Components(place->format), 3); ++k) {
                const float d = Read(q + place->offset + k * 4) - Read(p + place->offset + k * 4);
                far += d * d;
            }
            if (!(far <= j.limit * j.limit)) continue;
        }
        for (int i = 0; i < count; ++i) {
            const uint8_t *x = p + inputs[i]->offset, *y = q + inputs[i]->offset;
            uint8_t* to = out + j.to + v + inputs[i]->offset;
            switch (const Attribute format = inputs[i]->format) {
            case Attribute::Uint8x4: break;
            case Attribute::Unorm8x4: case Attribute::Unorm8x4Bgra:
                for (int k = 0; k < 4; ++k) to[k] = uint8_t(std::lround(Mix(x[k], y[k], t)));
                break;
            case Attribute::Snorm8x4:
                for (int k = 0; k < 4; ++k) to[k] = uint8_t(int8_t(std::lround(Mix(int8_t(x[k]), int8_t(y[k]), t))));
                break;
            case Attribute::Snorm16x2: case Attribute::Snorm16x4:
                for (int k = 0; k < Components(format); ++k) {
                    int16_t from, now;
                    std::memcpy(&from, x + k * 2, 2), std::memcpy(&now, y + k * 2, 2);
                    now = int16_t(std::lround(Mix(from, now, t)));
                    std::memcpy(to + k * 2, &now, 2);
                }
                break;
            default:
                for (int k = 0; k < Components(format); ++k) {
                    const float f = Mix(Read(x + k * 4), Read(y + k * 4), t);
                    std::memcpy(to + k * 4, &f, 4);
                }
            }
        }
    }
}

void Blend::Grow(const Growth& g, float t, uint8_t* out) const {
    const VertexLayout& layout = (*layouts_)[g.layout];
    const VertexLayout::Input *place = nullptr, *colour = nullptr;
    for (int i = 0; i < layout.count; ++i) {
        const VertexLayout::Input& in = layout.input[size_t(i)];
        if (in.stream) continue;
        if (in.location == 0) place = &in;
        if (in.location == 2 && (in.format == Attribute::Unorm8x4 || in.format == Attribute::Unorm8x4Bgra)) colour = &in;
    }
    if (!place || !colour) return;
    const uint32_t size = uint32_t(g.stride) * g.group;
    const uint8_t *from = older_->vertices.data() + g.from, *now = newer_->vertices.data() + g.at, *next = now + g.count * size;
    float way[3]{}, far = 0;
    const int components = std::min(Components(place->format), 3);
    for (int k = 0; k < components; ++k) {
        way[k] = (Read(from + place->offset + k * 4) - Read(next + place->offset + k * 4)) * (1 - t);
        far += way[k] * way[k];
    }
    if (!(far <= g.limit * g.limit * (1 - t) * (1 - t))) std::fill(way, way + 3, 0.0f);
    const float alpha = next[colour->offset + 3], bright = alpha > 0 ? Mix(from[colour->offset + 3], alpha, t) / alpha : 1;
    for (uint32_t i = 0; i < g.count; ++i) {
        const bool there = t * float(g.count) >= float(g.count - i) - 0.001f;
        for (uint32_t v = i * size; v < (i + 1) * size; v += g.stride) {
            const uint8_t* p = now + v;
            uint8_t* to = out + g.at + v;
            for (int k = 0; k < components; ++k) {
                const float f = Read(p + place->offset + k * 4) + way[k];
                std::memcpy(to + place->offset + k * 4, &f, 4);
            }
            to[colour->offset + 3] = there ? uint8_t(std::lround(std::min(p[colour->offset + 3] * bright, 255.0f))) : 0;
        }
    }
}

void Blend::Apply(float t, uint8_t* uniforms, uint8_t* vertices) const {
    if (t >= 1) return;
    float a[20], b[20], out[20];
    for (const Job& j : jobs_) {
        const uint8_t *from = older_->uniforms.data() + j.from, *to = newer_->uniforms.data() + j.to;
        switch (j.kind) {
        case Moving::Vertices: Vertices(j, t, vertices); break;
        case Moving::View:
        case Moving::Rigid:
            std::memcpy(a, from, j.bytes), std::memcpy(b, to, j.bytes);
            (j.kind == Moving::View ? View : Rigid)(a, b, t, out);
            std::memcpy(uniforms + j.to, out, j.bytes);
            break;
        case Moving::Skin:
        case Moving::Values:
            for (uint32_t i = 0; i < j.bytes; i += 4) {
                const float x = Read(from + i), y = Read(to + i);
                const bool scroll = j.kind == Moving::Values && i / 16 - j.group < j.inputs;
                const float f = scroll ? MixTurning(x, y, t) : Mix(x, y, t);
                std::memcpy(uniforms + j.to + i, &f, 4);
            }
            break;
        }
    }
    for (const Growth& g : growths_) Grow(g, t, vertices);
}

void Blend::Late(const Frame& frame, const float* moved, uint8_t* uniforms, uint8_t* vertices) {
    const float* m = moved;
    float before[16], after[16];
    bool any = false;
    for (const Moving& v : frame.moving) {
        if (v.kind != Moving::View || !v.main || v.bytes < 20 * sizeof(float)) continue;
        float f[20];
        std::memcpy(f, uniforms + v.at, sizeof f);
        if (f[12] == 0 && f[13] == 0 && f[14] == 0) continue;  // the screen's own view
        if (!any) std::memcpy(before, f, sizeof before);
        for (int r = 0; r < 4; ++r) {
            const float x = f[r * 4], y = f[r * 4 + 1], z = f[r * 4 + 2];
            for (int c = 0; c < 4; ++c) f[r * 4 + c] = x * m[c] + y * m[4 + c] + z * m[8 + c] + (c == 3 ? f[r * 4 + 3] : 0);
        }
        // The eye goes the other way: the turn's rows are its columns backwards
        const float x = f[16] - m[3], y = f[17] - m[7], z = f[18] - m[11];
        for (int c = 0; c < 3; ++c) f[16 + c] = x * m[c] + y * m[4 + c] + z * m[8 + c];
        if (!any) std::memcpy(after, f, sizeof after);
        any = true;
        std::memcpy(uniforms + v.at, f, sizeof f);
    }
    if (!any) return;
    for (const Anchor& a : frame.anchors) {
        const auto row = [&a](const float* r) { return r[0] * a.place[0] + r[1] * a.place[1] + r[2] * a.place[2] + r[3]; };
        const float w = row(before + 12), wide = row(after + 12);
        if (!(w > 1e-3f) || !(wide > 1e-3f)) continue;
        const float dx = (row(after) / wide - row(before) / w) * a.half[0], dy = (row(before + 4) / w - row(after + 4) / wide) * a.half[1];
        const auto move = [dx, dy](uint8_t* px, uint8_t* py) {
            const float x = Read(px) + dx, y = Read(py) + dy;
            std::memcpy(px, &x, 4), std::memcpy(py, &y, 4);
        };
        if (a.matrix) move(uniforms + a.at, uniforms + a.at + 16);
        for (uint32_t i = 0; i < a.count; ++i) move(vertices + a.at + i * a.stride, vertices + a.at + i * a.stride + 4);
    }
}

bool Blend::Hold(const Frame& frame, const Hand& hand, uint8_t* uniforms, float (&cursor)[3]) {
    float view[20];
    const auto isView = [&](const Moving& v) {
        if (v.kind != Moving::View || !v.main || v.bytes < sizeof view) return false;
        std::memcpy(view, uniforms + v.at, sizeof view);
        return view[12] != 0 || view[13] != 0 || view[14] != 0;  // (not the screen's own)
    };
    if (frame.held.empty() || std::none_of(frame.moving.begin(), frame.moving.end(), isView)) return false;
    // The point of the ground that the view has under the pointer: on three planes
    V3 to{hand.place[0], hand.place[1], hand.place[2]};
    if (hand.cursor && hand.follows) {
        const V3 ahead{view[12], view[13], view[14]}, normal{hand.normal[0], hand.normal[1], hand.normal[2]};
        const V3 across = V3{view[0], view[1], view[2]} - ahead * hand.pointer[0], down = V3{view[4], view[5], view[6]} - ahead * hand.pointer[1];
        const float a = view[15] * hand.pointer[0] - view[3], b = view[15] * hand.pointer[1] - view[7], c = Dot(normal, to);
        const V3 beside = Cross(down, normal);
        const float all = Dot(across, beside);
        if (std::fabs(all) > 1e-6f) {
            V3 at = (beside * a + Cross(normal, across) * b + Cross(across, down) * c) * (1 / all);
            if (Dot(ahead, at) + view[15] > 1e-3f) {
                at = at + V3{hand.beside[0], hand.beside[1], hand.beside[2]};
                const float far = Length(at - to);
                to = far > hand.reach ? to + (at - to) * (hand.reach / far) : at;
            }
        }
    }
    V3 way{0, 0, 0};
    bool first = true;
    for (const Held& h : frame.held) {
        float m[12];
        std::memcpy(m, uniforms + h.at, sizeof m);
        if (h.kind == Held::Cursor && hand.cursor) {
            if (first) way = to - V3{m[3], m[7], m[11]};
            first = false;
            m[3] += way.x, m[7] += way.y, m[11] += way.z;
        } else if (h.kind == Held::Aim && hand.aim) {
            std::copy_n(hand.rows, 12, m);
            for (int r = 0; r < 3; ++r) m[r * 4 + 3] += view[16 + r];
        } else {
            continue;
        }
        std::memcpy(uniforms + h.at, m, sizeof m);
    }
    cursor[0] = to.x, cursor[1] = to.y, cursor[2] = to.z;
    return !first;
}

}  // namespace fsw::gpu
