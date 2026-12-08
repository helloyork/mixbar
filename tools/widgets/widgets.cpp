// widgets: the widgets as pictures, without showing a window, and what painting them costs.
//
//   widgets wave <folder> [--pid N]
//        the waveform in every style, on dark and on light, at 100, 150 and 200 % (wave-96.png, -144, -192), and ten
//        pictures in a row of each style, a sixtieth of a second apart (wave-frames.png). Of made-up music, or of
//        what the program with this process id plays during the next seconds (tone.exe, say)
//   widgets cost [--width 360] [--height 96] [--dpi 144]
//        how long one picture of the waveform takes to work out, in every style

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#include "audio/capture.h"
#include "core/ui_thread.h"
#include "ui/offscreen.h"
#include "widgets/wave.h"
#include "widgets/wave_picture.h"

using namespace mixbar;
using namespace mixbar::widgets;
using audio::Frame;
using audio::kRate;
using audio::kSecond;
using audio::Ticks;

namespace {

constexpr float kWidth = 360, kHeight = 96, kAround = 16;  // DIPs
constexpr double kSeconds = 7;                             // of sound, more than the widest picture here shows
constexpr int kFrames = 10;

std::vector<std::wstring> g_args;

double Number(const wchar_t* name, double fallback) {
    for (size_t i = 0; i + 1 < g_args.size(); ++i)
        if (g_args[i] == name) return _wtof(g_args[i + 1].c_str());
    return fallback;
}

// A kick on every beat, a chord that swells, something like a voice on top, and a rest at the end of each bar.
Frame Music(int64_t i) {
    const double t = static_cast<double>(i) / kRate, beat = std::fmod(t, 0.5), bar = std::fmod(t, 4);
    const auto sine = [t](double hz) { return std::sin(2 * std::numbers::pi * hz * t); };
    if (bar > 3.5) return {};
    const double kick = std::exp(-beat * 14) * 0.6 * sine(62);
    const double chord = 0.07 * (1 + std::sin(t * 1.7)) * (sine(220) + sine(277) + sine(330)) / 2;
    const double voice = 0.22 * std::max(0.0, std::sin(t * 9.3) * std::sin(t * 2.3)) * sine(510);
    return {static_cast<float>(kick + chord + voice), static_cast<float>(kick + chord * 0.6 + voice)};
}

// Where the sound comes from: a ring that has been filled, and the time of the first picture.
struct Sound {
    std::shared_ptr<const audio::Ring> ring;
    Ticks end = 0;
};

Sound MadeUp() {
    constexpr Ticks kStart = 1'000'000'000;
    const auto ring = std::make_shared<audio::Ring>(kSeconds + 1, kStart);
    std::vector<Frame> all(static_cast<size_t>((kSeconds + 0.5) * kRate));
    for (size_t i = 0; i < all.size(); ++i) all[i] = Music(static_cast<int64_t>(i));
    for (size_t at = 0; at + kCellFrames <= all.size(); at += kCellFrames)
        ring->Append(kStart + static_cast<Ticks>(at) * kSecond / kRate, all.data() + at, kCellFrames, false);
    return {ring, kStart + static_cast<Ticks>(kSeconds * kSecond)};
}

Sound Recorded(DWORD pid) {
    audio::CaptureSource source;
    source.kind = audio::CaptureSource::Kind::Program;
    source.pid = pid;
    const audio::Capture capture(source, kSeconds + 1);
    const Ticks end = audio::Now() + static_cast<Ticks>((kSeconds + 0.5) * kSecond);
    while (audio::Now() < end) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
    }
    std::printf("state %d, %lld frames\n", static_cast<int>(capture.State().kind), static_cast<long long>(capture.Sound()->End()));
    return {capture.Sound(), end - kSecond / 2};
}

std::shared_ptr<ui::Pixels> Paint(const Wave& wave, const WaveLook& look, float scale, float width, float height) {
    auto pixels = std::make_shared<ui::Pixels>();
    pixels->width = static_cast<int>(std::lround(width * scale));
    pixels->height = static_cast<int>(std::lround(height * scale));
    pixels->data.resize(static_cast<size_t>(pixels->width) * pixels->height);
    WavePicture().Paint(wave, look, scale, *pixels);
    return pixels;
}

struct Example {
    WaveLook look;
    bool background = false;
};

std::vector<Example> Examples() {
    const ui::Color accent = ui::theme::MakeAccent(ui::Rgb(0x0078D4)).bright;
    return {
        {{.style = WaveStyle::Line}},
        {{.style = WaveStyle::Line, .ink = accent, .mirrored = false}},
        {{.style = WaveStyle::Filled, .lineWidth = 1.5f}},
        {{.style = WaveStyle::Filled, .ink = accent, .lineWidth = 1.5f, .mirrored = false}},
        {{.style = WaveStyle::Bars}},
        {{.style = WaveStyle::Bars, .ink = accent, .lineWidth = 4, .mirrored = false}},
        {{.style = WaveStyle::Bars, .ink = accent, .seam = 0}, true},
    };
}

void Ground(ui::Canvas& canvas, const ui::Rect& r, bool light) {
    canvas.Fill(r, 0, light ? ui::Rgb(0xFFFFFF) : ui::Rgb(0x14171C));
}

bool Sheet(const Sound& sound, int dpi, const std::wstring& path) {
    const float scale = dpi / 96.0f;
    const std::vector<Example> examples = Examples();
    const float column = kWidth + 2 * kAround, row = kHeight + kAround, height = examples.size() * row + kAround;
    ui::Offscreen sheet({2 * column, height}, scale);
    if (!sheet.Ok()) return false;
    ui::Canvas& canvas = sheet.GetCanvas();
    Wave wave(kSeconds);
    wave.Follow(*sound.ring, sound.end);
    for (int light = 0; light < 2; ++light) {
        Ground(canvas, {light * column, 0, column, height}, light != 0);
        for (size_t i = 0; i < examples.size(); ++i) {
            const ui::Rect at{light * column + kAround, i * row + kAround, kWidth, kHeight};
            if (examples[i].background) canvas.Fill(at, 12, ui::Rgb(0x1B1E24, 0.8f));
            const ui::Rect inside = examples[i].background ? ui::Rect{at.x + 12, at.y + 8, at.w - 24, at.h - 16} : at;
            canvas.Image(Paint(wave, examples[i].look, scale, inside.w, inside.h), inside);
        }
    }
    return sheet.Save(path);
}

// Under each other, so that what moves shows as a slant and anything else as a break in it.
bool Frames(const Sound& sound, const std::wstring& path) {
    constexpr float kScale = 2, kFrameWidth = 240, kFrameHeight = 44;
    const WaveStyle styles[] = {WaveStyle::Line, WaveStyle::Filled, WaveStyle::Bars};
    const float column = kFrameWidth + kAround, width = 3 * column + kAround, height = kFrames * kFrameHeight + 2 * kAround;
    ui::Offscreen sheet({width, height}, kScale);
    if (!sheet.Ok()) return false;
    ui::Canvas& canvas = sheet.GetCanvas();
    Ground(canvas, {0, 0, width, height}, false);
    Wave wave(kSeconds);
    for (int i = 0; i < kFrames; ++i) {
        wave.Follow(*sound.ring, sound.end + i * kSecond / 60);
        for (int s = 0; s < 3; ++s)
            canvas.Image(Paint(wave, {.style = styles[s]}, kScale, kFrameWidth, kFrameHeight),
                         {kAround + s * column, kAround + i * kFrameHeight, kFrameWidth, kFrameHeight});
    }
    return sheet.Save(path);
}

int Draw(const std::wstring& folder) {
    const DWORD pid = static_cast<DWORD>(Number(L"--pid", 0));
    const Sound sound = pid ? Recorded(pid) : MadeUp();
    bool good = true;
    for (const int dpi : {96, 144, 192}) good &= Sheet(sound, dpi, folder + L"\\wave-" + std::to_wstring(dpi) + L".png");
    good &= Frames(sound, folder + L"\\wave-frames.png");
    if (!good) std::printf("a picture could not be made: is the folder there?\n");
    return good ? 0 : 1;
}

int Cost() {
    const float scale = static_cast<float>(Number(L"--dpi", 144)) / 96;
    const float width = static_cast<float>(Number(L"--width", kWidth)), height = static_cast<float>(Number(L"--height", kHeight));
    constexpr int kTimes = 240;
    const Sound sound = MadeUp();
    LARGE_INTEGER rate;
    QueryPerformanceFrequency(&rate);
    for (const WaveStyle style : {WaveStyle::Line, WaveStyle::Filled, WaveStyle::Bars}) {
        Wave wave(WavePicture::SecondsIn(width) + 1);
        WavePicture picture;
        ui::Pixels out{static_cast<int>(width * scale), static_cast<int>(height * scale), {}};
        out.data.resize(static_cast<size_t>(out.width) * out.height);
        double all = 0, most = 0;
        for (int i = 0; i < kTimes; ++i) {
            LARGE_INTEGER from, to;
            QueryPerformanceCounter(&from);
            wave.Follow(*sound.ring, sound.end - 4 * kSecond + i * kSecond / 60);
            picture.Paint(wave, {.style = style}, scale, out);
            QueryPerformanceCounter(&to);
            const double ms = 1000.0 * static_cast<double>(to.QuadPart - from.QuadPart) / static_cast<double>(rate.QuadPart);
            all += ms;
            most = std::max(most, ms);
        }
        const char* names[] = {"line", "filled", "bars"};
        std::printf("%-6s %dx%d px: %.3f ms a picture, at most %.3f; %.2f %% of one core at 60 a second\n",
                    names[static_cast<int>(style)], out.width, out.height, all / kTimes, most, all / kTimes * 60 / 10);
    }
    return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    g_args.assign(argv + 1, argv + argc);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    ui_thread::Init();
    int result = 2;
    if (g_args.size() >= 2 && g_args[0] == L"wave") result = Draw(g_args[1]);
    else if (!g_args.empty() && g_args[0] == L"cost") result = Cost();
    else std::printf("see the top of tools/widgets/widgets.cpp\n");
    audio::WaitForCapturesToEnd(3000);
    ui_thread::Shutdown();
    CoUninitialize();
    return result;
}
