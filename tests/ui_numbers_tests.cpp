// The arithmetic under the ui: movements, colours, pixels, and what has to be drawn again.
#include "check.h"
#include "ui/dirty.h"
#include "ui/pixels.h"
#include "ui/text.h"
#include "ui_stage.h"

using namespace mixbar::ui;

TEST(UiTransitionsArrive) {
    for (const Curve curve : {kLinear, kEaseOut, kEaseIn, kEaseOutBack}) {
        CHECK(curve.At(0) == 0 && Near(curve.At(1), 1));
        Transition t(10);
        t.To(20, 5.0, 0.25f, curve);
        CHECK(Near(t.At(5.0), 10) && t.Moving(5.1) && t.At(5.25) == 20 && !t.Moving(5.25) && t.At(99) == 20);
    }
    Transition t(1);
    t.To(3, 0, 0);  // no time at all
    CHECK(t.At(0) == 3 && !t.Moving(0));
}

TEST(UiTransitionsTurnRoundWithoutAJump) {
    Transition t(0);
    t.To(100, 0, 0.2f);
    const float here = t.At(0.05);
    t.To(0, 0.05, 0.2f);
    CHECK(Near(t.At(0.05), here) && here > 50 && here < 100);
    CHECK(t.At(0.1) < here);
}

TEST(UiTheRestOfATransitionIsTheTransition) {
    // DWM runs a movement that we interrupted or redrew in the middle: from there on it must be the same one.
    for (const Curve curve : {kLinear, kEaseOut, kEaseIn, kEaseOutBack}) {
        Transition t(-40);
        t.To(260, 7, 0.3f, curve);
        for (const double from : {7.0, 7.1, 7.25}) {
            const Cubic c = t.Rest(from);
            CHECK(Near(c.seconds, static_cast<float>(7.3 - from)));
            for (float s = 0; s < c.seconds; s += 0.01f) {
                const float v = c.c0 + s * (c.c1 + s * (c.c2 + s * c.c3));
                CHECK(Near(v, t.At(from + s), 0.05f));
            }
        }
        CHECK(t.Rest(8).seconds == 0 && t.Rest(8).c0 == 260);
    }
}

TEST(UiPixelsAreRoundedTheSameEverywhere) {
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
        for (float v = -30; v < 30; v += 0.3f) {
            CHECK(OnPixel(SnapToPixel(v, scale), scale));
            CHECK(std::fabs(SnapToPixel(v, scale) - v) <= 0.501f / scale);
            CHECK(SnapToPixel(v, scale) <= SnapToPixel(v + 0.3f, scale));
        }
    }
}

// A letter in place of a glyph (Solo's S): its capitals as high as the glyph looks, in the middle of where the glyph would
// be, and on whole pixels, so that what the font puts on pixel edges stays sharp.
TEST(UiIconTextStandsWhereTheGlyphWould) {
    for (const float size : {16.0f, 20.0f, 22.0f}) {
        const IconTextLook s = IconTextFor(L"S", size);
        CHECK(s.format && Near(s.cap, kIconTextCap * size) && Near(s.cap / s.type, 0.7f, 0.01f));
        CHECK(s.advance > 0.4f * s.type && s.advance < 0.7f * s.type);  // a letter is narrower than the glyph's square
        CHECK(IconTextFor(L"SM", size).advance > 1.5f * s.advance);
        CHECK(IconTextFor(L"S", size).advance == s.advance);  // the same, measured once
    }
    CHECK(!IconTextFor(L"", 16).format);
    for (const float scale : {1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.5f}) {
        for (const Rect& box : {Rect{0, 0, 32, 30}, Rect{10, 7, 20, 20}, Rect{3.5f, 4, 28, 28}}) {
            for (const float advance : {7.7f, 8.3f, 15.1f}) {
                const float cap = 12;
                const Point pen = IconTextPen(box, advance, cap, scale);
                CHECK(OnPixel(pen.x, scale) && OnPixel(pen.y, scale));
                CHECK(std::fabs(pen.x + advance / 2 - box.Center().x) <= 0.501f / scale);
                CHECK(std::fabs(pen.y - cap / 2 - box.Center().y) <= 0.501f / scale);
            }
        }
    }
}

TEST(UiDirtyRectanglesStaySeparateWhileItPays) {
    DirtyRegion d;
    for (int i = 0; i < 6; ++i) d.Add({100, 20.0f + 54 * i, 260, 6});  // six meters
    CHECK(d.Rects().size() == 6);
    d.Add({100, 20, 100, 6});  // a part of one of them
    CHECK(d.Rects().size() == 6);
    d.Clear();
    d.Add({0, 0, 50, 10});
    d.Add({0, 10, 50, 10});  // two halves of one
    CHECK(d.Rects().size() == 1 && (d.Rects()[0] == Rect{0, 0, 50, 20}));
    d.Add({});
    CHECK(d.Rects().size() == 1);
    // However many there are, few drawing passes, and nothing left out.
    d.Clear();
    for (int i = 0; i < 40; ++i) d.Add({static_cast<float>(i * 37 % 400), static_cast<float>(i * 91 % 300), 5, 5});
    CHECK(d.Rects().size() <= DirtyRegion::kMost);
    for (int i = 0; i < 40; ++i) {
        const Rect r{static_cast<float>(i * 37 % 400), static_cast<float>(i * 91 % 300), 5, 5};
        bool covered = false;
        for (const Rect& q : d.Rects()) covered = covered || q.Contains(r);
        CHECK(covered);
    }
}

TEST(UiAnyAccentCanBeSeen) {
    const Color body = theme::kBody.Alpha(1);
    for (int r = 0; r <= 255; r += 51) {
        for (int g = 0; g <= 255; g += 51) {
            for (int b = 0; b <= 255; b += 51) {
                const Color c{r / 255.0f, g / 255.0f, b / 255.0f, 1};
                const theme::AccentColors a = theme::MakeAccent(c);
                CHECK(Contrast(a.fill, body) >= 2.15f);
                CHECK(Contrast(a.bright, body) >= 5.4f);
                CHECK(Contrast(a.onFill, a.fill) >= 2.15f);
                for (const Color& s : {a.fill, a.bright})
                    CHECK(s.r >= 0 && s.r <= 1 && s.g >= 0 && s.g <= 1 && s.b >= 0 && s.b <= 1 && s.a == 1);
            }
        }
    }
    // The accent itself, where it can be seen as it is.
    const Color blue = Rgb(0x0078D4);
    CHECK(theme::MakeAccent(blue).fill == blue);
}

TEST(UiLighterKeepsTheHue) {
    const Color grey = Lighten(Rgb(0x808080), 0.1f);
    CHECK(Near(grey.r, grey.g, 0.005f) && Near(grey.g, grey.b, 0.005f) && grey.r > 0.55f);
    const Color same = Lighten(Rgb(0xB55A46), 0);
    CHECK(Near(same.r, 0xB5 / 255.0f, 0.005f) && Near(same.g, 0x5A / 255.0f, 0.005f) && Near(same.b, 0x46 / 255.0f, 0.005f));
    const Color navy = Lighten(Rgb(0x0B1F5C), 0.3f);
    CHECK(navy.b > navy.g && navy.g > navy.r && navy.b > 0.6f);
    const Color white = Lighten(Rgb(0xFFB900), 1);
    CHECK(white.r > 0.99f && white.g > 0.99f && white.b > 0.99f);
}

TEST(UiShadowsFadeFromTheEdge) {
    const auto at = [](float x, float y) { return BoxShadow(x, y, 100, 60, 14, 12); };
    CHECK(Near(at(0, 0), 1, 0.01f));
    CHECK(Near(at(100, 0), 0.5f, 0.01f) && Near(at(0, 60), 0.5f, 0.01f));  // half dark on a long edge
    CHECK(at(150, 0) < 0.001f && at(0, 110) < 0.001f);
    CHECK(Near(at(90, 50), at(-90, -50), 0.0001f));
    CHECK(at(100, 60) < 0.25f);  // less at a rounded corner than at a square one
    float last = 2;
    for (float x = 0; x < 150; ++x) {
        CHECK(at(x, 10) <= last + 0.0001f);
        last = at(x, 10);
    }
}

TEST(UiIconsAreMadeSmallerByAveraging) {
    Pixels checker{8, 8, std::vector<uint32_t>(64)};
    for (int i = 0; i < 64; ++i) checker.data[i] = (i + i / 8) % 2 ? 0xFFFFFFFF : 0xFF000000;
    const Pixels half = Shrink(checker, 4, 4);
    CHECK(half.width == 4 && half.height == 4);
    for (const uint32_t p : half.data) CHECK((p >> 24) == 255 && (p & 255) >= 126 && (p & 255) <= 129);
    const Pixels odd = Shrink(checker, 3, 3);  // pixels that cover parts of others
    uint32_t sum = 0;
    for (const uint32_t p : odd.data) sum += p & 255;
    CHECK(odd.data.size() == 9 && sum / 9 >= 125 && sum / 9 <= 130);
    CHECK(Shrink(checker, 16, 16).width == 8);  // never larger

    CHECK(BestIconSize({16, 32, 48, 256}, 36) == 48);
    CHECK(BestIconSize({256, 48, 32, 16}, 48) == 48);
    CHECK(BestIconSize({16, 32}, 54) == 32);
    CHECK(BestIconSize({}, 36) == 0);
}
