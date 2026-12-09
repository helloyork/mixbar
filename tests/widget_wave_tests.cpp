// From samples to heights to pixels: what has been drawn keeps its shape while it moves, whatever the sound and
// however unevenly it arrives.
#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <optional>
#include <vector>

#include "audio/ring.h"
#include "check.h"
#include "ui_stage.h"
#include "widgets/wave.h"
#include "widgets/wave_picture.h"
#include "widgets/wave_settings.h"
#include "widgets/wave_view.h"

using namespace mixbar;
using namespace mixbar::widgets;
using audio::Frame;
using audio::kRate;
using audio::kSecond;
using audio::Ring;
using audio::Ticks;

namespace {

constexpr Ticks kMs = kSecond / 1000;
constexpr Ticks kStart = 987'654'321'098;

Frame Sine(int64_t i, float amplitude, float hz = 440) {
    const float v = amplitude * static_cast<float>(std::sin(2 * std::numbers::pi * hz * static_cast<double>(i) / kRate));
    return {v, v};
}

// Something with beats, pauses and different loudnesses.
Frame Music(int64_t i) {
    const double t = static_cast<double>(i) / kRate, beat = std::fmod(t, 0.5);
    const double loud = std::exp(-beat * 9) * 0.8 + 0.08 * (1 + std::sin(t * 2.1));
    return Sine(i, static_cast<float>(std::fmod(t, 4) < 3.4 ? loud : 0), 180);
}

// Plays into a ring as Windows delivers: pieces of 10 ms, each up to `late` ms after its time.
struct Player {
    Ring ring{3, kStart};
    std::function<Frame(int64_t)> sound;
    int64_t written = 0;
    int late = 0;

    // Everything that has been delivered by then.
    void Until(Ticks now) {
        std::vector<Frame> piece(kCellFrames);
        for (;;) {
            const Ticks at = kStart + written * kSecond / kRate;
            const int delay = late ? static_cast<int>(written / kCellFrames * 7919 % late) : 0;
            if (at + (10 + delay) * kMs > now) return;
            for (size_t i = 0; i < piece.size(); ++i) piece[i] = sound(written + static_cast<int64_t>(i));
            // The times waver by up to half a millisecond, as they do.
            ring.Append(at + (written / kCellFrames % 3 - 1) * kMs / 2, piece.data(), piece.size(), false);
            written += kCellFrames;
        }
    }
};

// Follows the player with 60 pictures a second up to `seconds`.
void Watch(Player& player, Wave& wave, double seconds, const std::function<void(Ticks)>& each = [](Ticks) {}) {
    for (int i = 1; i <= static_cast<int>(seconds * 60); ++i) {
        const Ticks now = kStart + i * kSecond / 60;
        player.Until(now);
        wave.Follow(player.ring, now);
        each(now);
    }
}

float SettledHeight(const std::function<Frame(int64_t)>& sound) {
    Player player{.sound = sound};
    Wave wave(4);
    Watch(player, wave, 2);
    return wave.At(wave.Edge() - 80);
}

ui::Pixels Canvas(int width, int height) { return {width, height, std::vector<uint32_t>(static_cast<size_t>(width) * height)}; }
uint32_t AlphaAt(const ui::Pixels& p, int x, int y) { return p.data[static_cast<size_t>(y) * p.width + x] >> 24; }

// How high the shape is in each column, from the darkness of it.
std::vector<double> Outline(const ui::Pixels& p) {
    std::vector<double> all(static_cast<size_t>(p.width));
    for (int x = 0; x < p.width; ++x)
        for (int y = 0; y < p.height; ++y) all[x] += AlphaAt(p, x, y) / 255.0;
    return all;
}

constexpr WaveStyle kStyles[] = {WaveStyle::Line, WaveStyle::Filled, WaveStyle::Bars};

}  // namespace

TEST(WaveLevelOfWhatIsKnown) {
    std::vector<Frame> sine(kCellFrames), half(kCellFrames), left(kCellFrames), square(kCellFrames, Frame{1, 1});
    for (int i = 0; i < kCellFrames; ++i) {
        sine[i] = Sine(i, 1, 500);
        half[i] = {std::max(0.0f, sine[i].left), std::max(0.0f, sine[i].left)};
        left[i] = {sine[i].left, 0};
    }
    CHECK(std::fabs(LevelOf(sine.data(), sine.size()) - 1) < 0.001f);
    CHECK(LevelOf(left.data(), left.size()) == LevelOf(sine.data(), sine.size()));  // on one side as high as on both
    CHECK(std::fabs(LevelOf(half.data(), half.size()) - std::sqrt(0.5f)) < 0.001f);  // half of the energy
    for (Frame& f : half) f = {-f.left, -f.right};
    CHECK(std::fabs(LevelOf(half.data(), half.size()) - std::sqrt(0.5f)) < 0.001f);  // whichever half
    CHECK(LevelOf(nullptr, 0) == 0);
    CHECK(HeightOf(LevelOf(square.data(), square.size())) == 1);  // louder than a full sine, and no higher
}

TEST(WaveHeightsHaveOneScale) {
    CHECK(HeightOf(0) == 0 && HeightOf(0.0001f) == 0 && HeightOf(1) == 1 && HeightOf(8) == 1);
    CHECK(HeightOf(std::nanf("")) == 0);
    CHECK(HeightOf(0.001f) > 0);  // a tone at -60 dBFS is something
    // Half the volume is the same picture, lower by one factor.
    CHECK(std::fabs(HeightOf(0.4f) / HeightOf(0.2f) - HeightOf(0.02f) / HeightOf(0.01f)) < 0.001f);
    for (float v = 0.001f; v < 1; v *= 1.1f) CHECK(HeightOf(v * 1.1f) >= HeightOf(v));
}

TEST(WaveOfSilenceIsFlat) {
    Player player{.sound = [](int64_t) { return Frame{}; }};
    Wave wave(4);
    Watch(player, wave, 3);
    for (double m = wave.Edge() - 390; m < wave.Edge() + 3; m += 0.3) CHECK(wave.At(m) == 0);
    CHECK(std::fabs(wave.QuietFor() - 3) < 0.05);
    // The noise of 16 bits is silence too.
    CHECK(SettledHeight([](int64_t i) { return Frame{(i * 7919 % 3 - 1) / 32768.0f, 0}; }) == 0);
}

TEST(WaveOfFullScaleFillsThePictureAndNoMore) {
    CHECK(std::fabs(SettledHeight([](int64_t i) { return Sine(i, 1); }) - 1) < 0.01f);
    CHECK(SettledHeight([](int64_t i) { return Frame{i / 50 % 2 ? 1.0f : -1.0f, 0}; }) <= 1);
    CHECK(std::fabs(SettledHeight([](int64_t i) { return Sine(i, 0.25f); }) - 0.5f) < 0.01f);
}

TEST(WaveOfASteadyToneIsSteady) {
    // Also for a bass, of which a cell holds less than one swing.
    for (const float hz : {50.0f, 63.0f, 440.0f, 5000.0f}) {
        Player player{.sound = [hz](int64_t i) { return Sine(i, 0.3f, hz); }};
        Wave wave(4);
        Watch(player, wave, 3);
        float least = 1, most = 0;
        for (double m = wave.Edge() - 200; m < wave.Edge() - 40; m += 0.5) least = std::min(least, wave.At(m)), most = std::max(most, wave.At(m));
        CHECK(most - least < 0.06f * most);
    }
}

TEST(WaveKeepsItsShapeWhileItMoves) {
    for (const float smoothing : {0.0f, 0.4f, 1.0f}) {
        Player player{.sound = Music, .late = 25};
        Wave wave(5);
        wave.SetSmoothing(smoothing);
        std::vector<float> before;
        int64_t from = 0;
        int changed = 0, shrank = 0;
        Watch(player, wave, 6, [&](Ticks) {
            std::vector<float> now;
            const int64_t first = std::max<int64_t>(static_cast<int64_t>(wave.Edge()) - 350, 0);
            const int64_t end = static_cast<int64_t>(wave.Edge());
            for (int64_t c = first; c < end; ++c) now.push_back(wave.At(c + 0.25));
            for (int64_t c = first; c < from + static_cast<int64_t>(before.size()); ++c) {
                const float was = before[static_cast<size_t>(c - from)], is = now[static_cast<size_t>(c - first)];
                if (c < end - 45 && was != is) ++changed;
                if (is < was - 1e-6f) ++shrank;
            }
            before = std::move(now);
            from = first;
        });
        CHECK(changed == 0);  // nothing that is more than the smoothing's reach away from the newest sound
        CHECK(shrank == 0);   // and nearer to it, nothing ever goes back
    }
}

TEST(WaveMovesByTheClockNotByTheArrivals) {
    Player player{.sound = Music, .late = 25};
    Wave wave(5);
    double last = 0;
    float worst = 0;
    Watch(player, wave, 6, [&](Ticks now) {
        const double step = wave.Edge() - last;
        if (now > kStart + kSecond) worst = std::max(worst, static_cast<float>(std::fabs(step - kCellsPerSecond / 60)));
        last = wave.Edge();
    });
    CHECK(worst < 0.02f);  // cells: less than a fiftieth of a pixel
    CHECK(std::fabs(wave.Edge() - (600 - 3)) < 0.2);
}

TEST(WaveGoesOnAfterAPause) {
    // As of a device: nothing arrives at all while nothing plays, and then the clock has gone on.
    Wave wave(4);
    Ring ring(3, kStart);
    std::vector<Frame> piece(kCellFrames);
    const auto play = [&](Ticks at, int pieces) {
        for (int n = 0; n < pieces; ++n, at += 10 * kMs) {
            for (int i = 0; i < kCellFrames; ++i) piece[i] = Sine(i, 0.5f, 500);
            ring.Append(at, piece.data(), piece.size(), n == 0);
            wave.Follow(ring, at + 10 * kMs);
        }
        return at;
    };
    Ticks end = play(kStart, 100);
    CHECK(wave.QuietFor() < 0.05);
    for (int i = 1; i <= 600; ++i) wave.Follow(ring, end + i * kSecond / 60);
    CHECK(std::fabs(wave.QuietFor() - 10) < 0.1);
    CHECK(wave.SilentSince(wave.Edge() - 400) && !wave.SilentSince(wave.Edge() - 1100));
    CHECK(wave.At(wave.Edge() - 200) == 0);
    // An hour later: it does not go through all of that hour.
    end = play(end + 3600 * kSecond, 100);
    CHECK(wave.QuietFor() < 0.05);
    CHECK(std::fabs(wave.At(wave.Edge() - 50) - HeightOf(0.5f)) < 0.02f);
    CHECK(wave.At(wave.Edge() - 200) == 0);
}

TEST(WaveStartsAgainOnAnotherRing) {
    Player first{.sound = [](int64_t i) { return Sine(i, 1); }}, second{.sound = [](int64_t) { return Frame{}; }};
    Wave wave(4);
    Watch(first, wave, 5);
    wave.Restart();
    CHECK(wave.QuietFor() == 0);
    Watch(second, wave, 1);
    for (double m = wave.Edge() - 390; m < wave.Edge() + 3; m += 1) CHECK(wave.At(m) == 0);
}

TEST(WaveSmoothingCanBeChangedOnTheWay) {
    Player a{.sound = Music}, b{.sound = Music};
    Wave changed(4), same(4);
    same.SetSmoothing(0.9f);
    Watch(a, changed, 3);
    changed.SetSmoothing(0.9f);
    Watch(b, same, 3);
    for (double m = same.Edge() - 300; m < same.Edge(); m += 0.7) CHECK(std::fabs(changed.At(m) - same.At(m)) < 1e-5f);
}

TEST(WavePictureMovesAndDoesNotChange) {
    // Two pictures that are exactly three pixels of time apart are the same one, moved by three pixels, away from the
    // ends, where it fades.
    for (const WaveStyle style : kStyles) {
        for (const bool mirrored : {true, false}) {
            for (const float scale : {1.0f, 1.5f, 2.0f}) {
                const int width = static_cast<int>(300 * scale), height = static_cast<int>(60 * scale);
                Player player{.sound = Music};
                Wave wave(7);
                WavePicture picture;
                const WaveLook look{.style = style, .mirrored = mirrored};
                Watch(player, wave, 6);
                ui::Pixels before = Canvas(width, height), after = Canvas(width, height);
                const double edge = wave.Edge();
                picture.Paint(wave, look, scale, before);
                const Ticks later = kStart + 6 * kSecond + static_cast<Ticks>(std::llround(3 / (kDipsPerSecond * scale) * kSecond));
                player.Until(later);
                wave.Follow(player.ring, later);
                picture.Paint(wave, look, scale, after);
                const double moved = (wave.Edge() - edge) / kCellsPerSecond * kDipsPerSecond * scale;
                CHECK(std::fabs(moved - 3) < 0.02);
                int worst = 0;
                for (int y = 0; y < height; ++y)
                    for (int x = static_cast<int>(92 * scale); x < width - static_cast<int>(30 * scale); ++x)
                        worst = std::max(worst, std::abs(static_cast<int>(AlphaAt(before, x + 3, y)) - static_cast<int>(AlphaAt(after, x, y))));
                CHECK(worst <= 12);  // of 255: the hundredths of a pixel above, on the steepest edges
            }
        }
    }
}

TEST(WavePictureStaysInsideAndIsSymmetric) {
    Player player{.sound = [](int64_t i) { return Sine(i, 1); }};
    Wave wave(7);
    WavePicture picture;
    Watch(player, wave, 6);
    for (const WaveStyle style : kStyles) {
        for (const float width : {1.0f, 2.5f, 6.0f}) {
            ui::Pixels out = Canvas(300, 60);
            picture.Paint(wave, {.style = style, .lineWidth = width, .mirrored = true, .seam = 0}, 1, out);
            uint32_t most = 0;
            for (int x = 120; x < 280; ++x) {
                most = std::max(most, AlphaAt(out, x, 30));
                if (style == WaveStyle::Line) continue;  // it goes from one side to the other
                for (int y = 0; y < 30; ++y) CHECK(std::abs(static_cast<int>(AlphaAt(out, x, y)) - static_cast<int>(AlphaAt(out, x, 59 - y))) <= 1);
            }
            CHECK(most > 60);
            // Full scale comes up to the edge and is not cut off there: the corners of a bar are still round.
            const std::vector<double> outline = Outline(out);
            CHECK(*std::max_element(outline.begin(), outline.end()) <= 60.01);
        }
    }
}

TEST(WavePictureOfSilenceIsTheSameInEveryFrame) {
    Player player{.sound = [](int64_t) { return Frame{}; }};
    Wave wave(7);
    WavePicture picture;
    Watch(player, wave, 2);
    for (const WaveStyle style : {WaveStyle::Line, WaveStyle::Filled}) {
        ui::Pixels a = Canvas(200, 40), b = Canvas(200, 40);
        picture.Paint(wave, {.style = style}, 1, a);
        const Ticks later = kStart + 2 * kSecond + 37 * kMs;
        player.Until(later);
        wave.Follow(player.ring, later);
        picture.Paint(wave, {.style = style}, 1, b);
        CHECK(a.data == b.data);
        CHECK(AlphaAt(a, 100, 20) > 100);  // a line is left
        CHECK(AlphaAt(a, 100, 5) == 0);
    }
}

// Heights that are given and not heard, in a picture that does not move: all of them, and nothing fades at the edges.
TEST(WavePictureOfAHeldWaveIsAsClearAtBothEdges) {
    Wave wave(4);
    wave.Hold(std::vector<float>(static_cast<size_t>(200 / kDipsPerSecond * kCellsPerSecond) + 1, 0.5f), 200 / kDipsPerSecond * kCellsPerSecond);
    CHECK(std::fabs(wave.At(wave.Edge() - 30) - 0.5f) < 0.01f && std::fabs(wave.At(wave.Edge() - 200) - 0.5f) < 0.01f);
    WavePicture picture;
    for (const WaveStyle style : {WaveStyle::Filled, WaveStyle::Bars}) {
        WaveLook look{.style = style, .seam = 0, .moves = false};
        const int pitch = style == WaveStyle::Bars ? static_cast<int>(WavePicture::PitchOfBars(look, 1)) : 1, width = 198 / pitch * pitch;
        ui::Pixels still = Canvas(width, 40), moving = Canvas(width, 40);
        picture.Paint(wave, look, 1, still);
        look.moves = true;
        picture.Paint(wave, look, 1, moving);
        uint32_t left = 0, leftMoving = 0, middle = 0;
        for (int x = 0; x < 12; ++x) {
            left = std::max(left, AlphaAt(still, x, 20));
            leftMoving = std::max(leftMoving, AlphaAt(moving, x, 20));
            middle = std::max(middle, AlphaAt(still, width / 2 + x, 20));
        }
        CHECK(middle > 60 && left >= middle - 2 && leftMoving < middle / 2);
    }
}

TEST(WavePictureOfNoSizeIsNothing) {
    Wave wave(1);
    WavePicture picture;
    for (const WaveStyle style : kStyles) {
        ui::Pixels none, tiny = Canvas(1, 1), flat = Canvas(50, 2);
        picture.Paint(wave, {.style = style}, 2, none);
        picture.Paint(wave, {.style = style}, 2, tiny);
        picture.Paint(wave, {.style = style, .lineWidth = 6}, 2, flat);
    }
    CHECK(true);
}

TEST(WaveSettingsComeBackAsTheyWere) {
    WaveSettings w;
    CHECK(LoadWave(json::Value()) == w && LoadWave(SaveWave(w)) == w);
    for (const WaveStyle style : kStyles) {
        w = {.program = L"c:/music/player.exe", .programName = L"播放器", .style = style, .accent = false,
             .lineWidth = 4.25f, .smoothing = 0.7f, .mirrored = false, .fade = false};
        const std::optional<json::Value> read = json::Parse(json::Dump(SaveWave(w)));
        CHECK(read && LoadWave(*read) == w);
    }
}

TEST(WaveSettingsThatMakeNoSenseAreTheDefaults) {
    const std::optional<json::Value> v = json::Parse(
        R"({"program": 7, "programName": "gone", "style": "spiral", "colour": null, "lineWidth": 900, "smoothing": -3,
            "mirrored": "yes", "fade": 1, "later": [1]})");
    CHECK(v.has_value());
    if (!v) return;
    const WaveSettings w = LoadWave(*v);
    CHECK(w.program.empty() && w.programName.empty());
    CHECK(w.style == WaveSettings{}.style && w.accent && w.mirrored && w.fade);
    CHECK(w.lineWidth == WaveSettings::kMostLine && w.smoothing == 0);
    CHECK(SaveWave(w, *v)[L"later"].Items().size() == 1);  // from a newer Mixbar: not ours to throw away
}

TEST(WavePictureStandsOnOneStraightEdge) {
    // Filled, from the bottom: sound and silence end at the same height.
    Player player{.sound = Music};
    Wave wave(7);
    WavePicture picture;
    Watch(player, wave, 6);
    ui::Pixels out = Canvas(300, 60);
    picture.Paint(wave, {.style = WaveStyle::Filled, .lineWidth = 2, .mirrored = false, .seam = 0}, 1, out);
    for (int x = 100; x < 290; ++x) CHECK(AlphaAt(out, x, 59) > 90);
}

TEST(PaceKeepsEveryFrameOfASlowMonitorAndSixtyOfAFastOne) {
    for (const double hz : {50.0, 59.94, 60.0, 75.0, 120.0, 144.0, 165.0, 240.0}) {
        Pace pace(60);
        int drawn = 0;
        double last = 0, longest = 0;
        for (int i = 0; i < static_cast<int>(hz * 10); ++i) {
            // Every frame wavers, and some are held up by a third of a frame.
            const double now = 1000 + i / hz + (i * 7919 % 11) * 0.0001 + (i % 97 == 50 ? 0.33 / hz : 0);
            if (!pace.Due(now)) continue;
            if (drawn) longest = std::max(longest, now - last);
            last = now;
            ++drawn;
        }
        CHECK(std::abs(drawn - std::min(hz, 60.0) * 10) <= 2);
        CHECK(longest < 1 / std::min(hz, 60.0) + 1.5 / hz);
    }
}

namespace {

// A waveform in a window that is not there, with a player to listen to.
struct Screen {
    ui::Stage stage;
    Player player;
    std::shared_ptr<WaveSound> sound;
    WaveView* view;
    int told = 0;

    explicit Screen(std::function<Frame(int64_t)> what) : player{.sound = std::move(what)} {
        const double from = stage.time;
        // The player plays into the ring up to the moment somebody asks for the time.
        sound = std::make_shared<WaveSound>([this, from] {
            const Ticks now = kStart + std::llround((stage.time - from) * kSecond);
            player.Until(now);
            return now;
        });
        sound->ring = std::shared_ptr<const Ring>(std::shared_ptr<void>(), &player.ring);
        view = &stage.Add({0, 0, 300, 60}).SetRoot<WaveView>(sound);
        view->onQuietChanged = [this] { ++told; };
        stage.Drawn();
    }
};

}  // namespace

TEST(WaveViewDrawsOnlyWhileSomethingMoves) {
    // A second of sound, a long silence, and sound again.
    Screen s([](int64_t i) { return i < kRate || i >= 20 * kRate ? Sine(i, 0.3f) : Frame{}; });
    CHECK(s.stage.Run(1) > 50);
    CHECK(!s.view->Quiet() && s.told == 0);
    s.stage.Run(2.5);
    CHECK(s.view->Quiet() && s.told == 1);
    s.stage.Run(4.5);  // 300 DIPs are 5 seconds: at 8 the last of the sound has left the picture
    CHECK(!s.stage.scene.WantsFrame());
    CHECK(s.stage.Run(10) == 0);
    CHECK(s.stage.scene.NextTimer() >= 0);
    s.stage.Run(2.3);
    CHECK(!s.view->Quiet() && s.told == 2);
    CHECK(s.stage.Run(1) > 50);
}

TEST(WaveViewStopsOnceItIsGone) {
    Screen s([](int64_t i) { return i < kRate ? Sine(i, 0.3f) : Frame{}; });
    s.view->SetGone(WaveView::kQuiet + 0.5);
    s.stage.Run(3.3);
    CHECK(s.view->Quiet() && s.stage.scene.WantsFrame());  // it moves while it fades
    s.stage.Run(0.4);
    CHECK(s.stage.Run(5) == 0);
}

TEST(WaveViewWithNothingToListenToDoesNothing) {
    Screen s([](int64_t i) { return Sine(i, 0.3f); });
    s.stage.Run(1);
    s.sound->ring.reset();
    s.sound->wave.Restart();
    s.view->SoundChanged();
    s.stage.Run(0.2);
    CHECK(s.view->Quiet() && s.stage.Still());
}

TEST(WaveViewCanBeRemovedWhenItSaysItIsQuiet) {
    Screen s([](int64_t i) { return i < kRate ? Sine(i, 0.3f) : Frame{}; });
    s.view->onQuietChanged = [&s] { s.stage.scene.RemoveLayer(*s.stage.scene.Layers().front()); };
    s.stage.Run(5);
    CHECK(s.stage.scene.Layers().empty() && s.stage.Still());
    // And the next view of the same sound has all of it.
    CHECK(s.sound->wave.At(50) > 0.4f);
}
