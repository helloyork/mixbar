// Which parts of a surface have to be drawn again.
//
// A handful of separate rectangles rather than one around them all: six level meters that move at
// once are six thin strips, not a panel. Rectangles that are nearly one become one, because each
// costs a drawing pass of its own.
#pragma once

#include <vector>

#include "ui/geometry.h"

namespace mixbar::ui {

class DirtyRegion {
public:
    static constexpr size_t kMost = 8;

    void Add(Rect r) {
        if (r.Empty()) return;
        // Merging can make the result overlap what it did not overlap before, so start over each time.
        for (size_t i = 0; i < rects_.size();) {
            if (rects_[i].Contains(r)) return;
            if (!Worth(rects_[i], r)) {
                ++i;
                continue;
            }
            r = Union(rects_[i], r);
            rects_.erase(rects_.begin() + i);
            i = 0;
        }
        rects_.push_back(r);
        if (rects_.size() > kMost) MergeCheapest();
    }
    void Clear() { rects_.clear(); }
    bool Empty() const { return rects_.empty(); }
    const std::vector<Rect>& Rects() const { return rects_; }

private:
    static float Waste(const Rect& a, const Rect& b) { return Union(a, b).Area() - a.Area() - b.Area(); }
    static bool Worth(const Rect& a, const Rect& b) { return Waste(a, b) <= 0.25f * (a.Area() + b.Area()); }

    void MergeCheapest() {
        size_t a = 0, b = 1;
        for (size_t i = 0; i < rects_.size(); ++i)
            for (size_t j = i + 1; j < rects_.size(); ++j)
                if (Waste(rects_[i], rects_[j]) < Waste(rects_[a], rects_[b])) a = i, b = j;
        const Rect both = Union(rects_[a], rects_[b]);
        rects_.erase(rects_.begin() + b);
        rects_.erase(rects_.begin() + a);
        Add(both);
    }

    std::vector<Rect> rects_;
};

}  // namespace mixbar::ui
