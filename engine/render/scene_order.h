#pragma once
// A chip that draws in tiles stores a target's picture after every scene and loads it for the next one there: the colour, and
// the depth as well as long as it is needed. A picture that is interrupted for another target's sake pays for all of that
// once more. But what interrupts it, like the mirror of a water, can just as well be drawn before it, as long as neither
// of the two looks at what the other one draws.
#include <algorithm>
#include <utility>
#include <vector>

#include "render/gpu.h"

namespace fsw::gpu {

// Some commands of a frame, one after the other
struct Span {
    uint32_t from = 0, to = 0;
    bool operator==(const Span&) const = default;
};

class SceneOrder {
public:
    // The frame's commands in an order that interrupts its pictures less often
    const std::vector<Span>& Find(const Frame& frame, const Tables& tables) {
        Cut(frame);
        for (size_t k = 2; k < pieces_.size(); ++k)
            if (const Run w = Before(k); w.end < k && CanWait(w, k, frame, tables)) std::rotate(At(w.begin), At(w.end), At(k));
        order_.clear();
        for (const Piece& p : pieces_) {
            if (!order_.empty() && order_.back().to == p.span.from) order_.back().to = p.span.to;
            else order_.push_back(p.span);
        }
        return order_;
    }

private:
    // Without a break in one target, or a copy into it
    struct Piece {
        Span span;
        Handle colour = 0, depth = 0;
        Handle from = 0;    // of a copy
        bool sets = false;  // begins with its target: what was before means nothing to it
        bool Is(Handle c, Handle d) const { return !from && colour == c && (!d || !depth || depth == d); }
        bool Draws(Handle h) const { return h && (h == colour || h == depth); }
    };
    struct Run { size_t begin, end; };  // pieces that are one scene
    std::vector<Piece>::iterator At(size_t i) { return pieces_.begin() + std::ptrdiff_t(i); }

    void Cut(const Frame& frame) {
        pieces_.clear();
        Handle colour = 0, depth = 0;
        const uint32_t n = uint32_t(frame.commands.size());
        uint32_t from = 0;  // a target alone interrupts nothing: up to the first thing drawn it belongs to no piece yet
        bool sets = false;
        const auto add = [&](uint32_t to) {
            if (pieces_.empty() || !pieces_.back().Is(colour, depth)) pieces_.push_back({{from, to}, colour, depth, 0, sets});
            Piece& p = pieces_.back();
            p.span.to = from = to, sets = false;
            if (!p.depth) p.depth = depth;
        };
        for (uint32_t i = 0; i < n; ++i) {
            const Command& c = frame.commands[i];
            if (c.kind == Command::SetTarget) {
                colour = c.colour, depth = c.depth, sets = true;
            } else if (c.kind == Command::Copy) {
                if (from < i) add(i);
                pieces_.push_back({{i, i + 1}, c.depth, 0, c.colour, false});
                from = i + 1;
            } else if (c.kind != Command::Viewport) {
                add(i + 1);
            }
        }
        if (from < n) add(n);
    }
    // The scene that k goes on with; none, or right before it already: ends at k
    Run Before(size_t k) const {
        const Piece& p = pieces_[k];
        size_t end = k;
        while (!p.from && end > 0 && !pieces_[end - 1].Is(p.colour, p.depth)) --end;
        if (p.from || end == 0) return {k, k};
        size_t begin = end - 1;
        Handle depth = pieces_[begin].depth;
        for (; begin > 0 && pieces_[begin - 1].Is(p.colour, depth); --begin)
            if (!depth) depth = pieces_[begin - 1].depth;
        return depth && p.depth && depth != p.depth ? Run{k, k} : Run{begin, end};
    }
    // Whether these can come right before k, after all that lies between them
    bool CanWait(Run waiting, size_t k, const Frame& frame, const Tables& tables) const {
        if (!pieces_[waiting.begin].sets) return false;
        bool copies = true;
        for (size_t m = waiting.end; m < k; ++m) {
            const Piece& p = pieces_[m];
            copies &= p.from != 0;
            for (size_t i = waiting.begin; i < waiting.end; ++i)
                if (const Piece& w = pieces_[i]; w.Draws(p.colour) || w.Draws(p.depth) || Reads(p, w, frame, tables) || Reads(w, p, frame, tables)) return false;
        }
        return copies || pieces_[k].sets;
    }
    static bool Reads(const Piece& p, const Piece& of, const Frame& frame, const Tables& tables) {
        bool depth = false;  // looks at the depth it is drawn with, too
        const auto shows = [&](Handle h) {
            depth |= h && h == of.depth;
            return h && h == of.colour;
        };
        if (p.from) return shows(p.from) || (depth && WritesDepth(of, frame, tables));
        const auto any = [&](const std::array<Handle, kTextures>& textures) {
            for (Handle h : textures)
                if (shows(h)) return true;
            return false;
        };
        for (uint32_t i = p.span.from; i < p.span.to; ++i) {
            const Command& c = frame.commands[i];
            if (c.kind == Command::DrawIndexed && any(frame.draws[c.index].texture)) return true;
            if (c.kind == Command::DrawKept)
                for (uint32_t n = c.index; n < c.index + c.count; ++n)
                    if (shows(frame.kept[n].texture) || any(tables.setups[frame.kept[n].setup].texture)) return true;
        }
        return depth && WritesDepth(of, frame, tables);
    }
    // What comes over a finished picture only tests its depth, if at all
    static bool WritesDepth(const Piece& p, const Frame& frame, const Tables& tables) {
        const auto writes = [](const State& s) { return (s.depthTest && s.depthWrite) || s.stencil; };
        for (uint32_t i = p.span.from; i < p.span.to; ++i) {
            const Command& c = frame.commands[i];
            if (c.kind == Command::Clear && c.mask & 6) return true;
            if (c.kind == Command::DrawIndexed && writes(frame.draws[c.index].state)) return true;
            if (c.kind == Command::DrawKept)
                for (uint32_t n = c.index; n < c.index + c.count; ++n)
                    if (writes(tables.setups[frame.kept[n].setup].state)) return true;
        }
        return false;
    }

    std::vector<Piece> pieces_;
    std::vector<Span> order_;
};

}  // namespace fsw::gpu
