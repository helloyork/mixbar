// record: Mixbar's recording and its replay buffer from the command line, and what is in the files it makes.
//
// <source> is `default` for everything that plays, `output:<part of its id>` for one device, or `pid:<n>` for a
// program. What comes out of the first two is the sound of whoever uses the computer: delete it.
//
//   record save <source> <seconds> <folder> [--saves N] [--every ms] [--keep s]
//        runs the replay buffer for so long and then saves N times, so many ms apart. --keep is replay.seconds
//   record cost <source> <seconds> [--draw] [--keep s]
//        what running it costs, and what is left of it afterwards. --draw also reads the newest sound and a
//        waveform of all of it 60 times a second
//   record share <source>
//        several users of one source, coming and going while a steady tone plays: one thread for all of them
//   record cycles <source> <n>
//        starts and stops n times; what that leaves behind
//   record draw <n>
//        how long one such reading takes, n times, on a full buffer
//   record analyse <file> --hz N [--on ms --off ms] [--not N] [--db N] [--mixed]
//        for a recording of tone.exe: length, frequency, level, pulses, and whether a sample is missing
//        anywhere. --not is the frequency of a tone that must not be in it. N has to be a multiple of 1000.
//        --mixed is for a steady tone with the sound of others on top, recorded from a device: its volume may
//        be in the level
//   record overlap <file> <file> ...
//        whether each file goes on where the one before it was: the same sound, only later
//   record exclusive <part of its id> <seconds>
//        takes a device for itself and plays silence, as some players do. Refuses the default device
//
// Files are read without any of Mixbar's code.

#include <windows.h>

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "audio/capture.h"
#include "audio/devices.h"
#include "core/log.h"
#include "core/ui_thread.h"
#include "features/replay.h"

using Microsoft::WRL::ComPtr;
using namespace mixbar;

namespace {

std::vector<std::wstring> g_args;

const std::wstring& Arg(size_t i) {
    static const std::wstring none;
    return i < g_args.size() ? g_args[i] : none;
}

double Number(const wchar_t* name, double fallback) {
    for (size_t i = 0; i + 1 < g_args.size(); ++i)
        if (g_args[i] == name) return _wtof(g_args[i + 1].c_str());
    return fallback;
}

bool Flag(const wchar_t* name) {
    return std::find(g_args.begin(), g_args.end(), name) != g_args.end();
}

void Print(const std::wstring& line) {
    std::string utf8(line.size() * 3 + 1, '\0');
    utf8.resize(WideCharToMultiByte(CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()), utf8.data(),
                                    static_cast<int>(utf8.size()), nullptr, nullptr));
    std::printf("%s\n", utf8.c_str());
    std::fflush(stdout);
}

double Ms() {
    return static_cast<double>(audio::Now()) / (audio::kSecond / 1000);
}

// Runs the message loop until `done` or for `ms`.
template <typename F>
bool PumpUntil(double ms, F done) {
    const double end = Ms() + ms;
    for (;;) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        if (done()) return true;
        const double left = end - Ms();
        if (left <= 0) return false;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(left) + 1, QS_ALLINPUT);
    }
}

void Pump(double ms) {
    PumpUntil(ms, [] { return false; });
}

bool ReadSource(const std::wstring& text, audio::CaptureSource* source) {
    if (text == L"default") return true;
    if (text.starts_with(L"pid:")) {
        source->kind = audio::CaptureSource::Kind::Program;
        source->pid = wcstoul(text.c_str() + 4, nullptr, 10);
        return true;
    }
    if (!text.starts_with(L"output:")) return false;
    source->kind = audio::CaptureSource::Kind::Output;
    for (const audio::OutputDevice& d : audio::ListOutputs())
        if (d.id.find(text.substr(7)) != std::wstring::npos) source->device = d.id;
    return !source->device.empty();
}

std::wstring Describe(const audio::CaptureState& s) {
    static const wchar_t* const kKinds[] = {L"starting", L"recording", L"no device", L"in use by another program", L"unsupported", L"failed"};
    return Fmt(L"%ls%ls%ls%ls (0x%08X)", kKinds[static_cast<int>(s.kind)], s.device.empty() ? L"" : (L" " + s.device).c_str(),
               s.silenced ? L", silenced" : L"", s.ended ? L", program ended" : L"", static_cast<unsigned>(s.error));
}

// ---------------------------------------------------------------- the buffer

int Save() {
    audio::CaptureSource source;
    if (!ReadSource(Arg(1), &source) || Arg(3).empty()) return 2;
    Store settings;
    settings.Section(L"replay").Set(L"folder", Arg(3));
    settings.Section(L"replay").Set(L"seconds", static_cast<int>(Number(L"--keep", 30)));
    Replay replay(settings);
    const double start = Ms();
    audio::CaptureState told;
    const auto watch = replay.Subscribe([&] {
        const Replay::State s = replay.Now();
        if (s.capture == told) return;
        told = s.capture;
        Print(Fmt(L"%8.0f ms  %ls", Ms() - start, Describe(told).c_str()));
    });
    replay.Start(source);
    Pump(_wtof(Arg(2).c_str()) * 1000);

    const int saves = static_cast<int>(Number(L"--saves", 1));
    int ended = 0, failed = 0;
    for (int i = 0; i < saves; ++i) {
        const double asked = Ms();
        replay.Save([&, asked](const SavedReplay& s) {
            ++ended;
            failed += s.outcome != SavedReplay::Outcome::Done;
            const ui::Notice n = ReplayNotice(s);
            Print(Fmt(L"saved %.3f s after %.0f ms | %ls | %ls", s.seconds, Ms() - asked, n.title.c_str(), n.text.c_str()));
        });
        Print(Fmt(L"%8.0f ms  Save returned after %.3f ms", asked - start, Ms() - asked));
        if (i + 1 < saves) Pump(Number(L"--every", 0));
    }
    PumpUntil(10000, [&] { return ended == saves; });
    return ended == saves && !failed ? 0 : 1;
}

// What this process has used so far, in ms. By its cycles: GetProcessTimes counts in steps of 15.6 ms.
double CpuMs() {
    // How many there are to a millisecond: the most that fit into a few of them with nothing else to do.
    static const double perMs = [] {
        double most = 0;
        for (int i = 0; i < 20; ++i) {
            ULONG64 before = 0, after = 0;
            const double start = Ms();
            QueryThreadCycleTime(GetCurrentThread(), &before);
            while (Ms() - start < 2) {}
            QueryThreadCycleTime(GetCurrentThread(), &after);
            most = std::max(most, static_cast<double>(after - before) / (Ms() - start));
        }
        return most;
    }();
    ULONG64 used = 0;
    QueryProcessCycleTime(GetCurrentProcess(), &used);
    return static_cast<double>(used) / perMs;
}

struct Usage {
    int threads = 0;
    DWORD handles = 0;
    double privateMb = 0, workingMb = 0;
};

Usage Measure() {
    Usage u;
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 t{sizeof(t)};
    for (BOOL more = Thread32First(all, &t); more; more = Thread32Next(all, &t)) {
        if (t.th32OwnerProcessID != GetCurrentProcessId()) continue;
        ++u.threads;
    }
    CloseHandle(all);
    GetProcessHandleCount(GetCurrentProcess(), &u.handles);
    PROCESS_MEMORY_COUNTERS_EX m{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof(m));
    u.privateMb = static_cast<double>(m.PrivateUsage) / (1 << 20);
    u.workingMb = static_cast<double>(m.WorkingSetSize) / (1 << 20);
    return u;
}

// The threads called "Mixbar capture".
int CaptureThreads() {
    int n = 0;
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 t{sizeof(t)};
    for (BOOL more = Thread32First(all, &t); more; more = Thread32Next(all, &t)) {
        if (t.th32OwnerProcessID != GetCurrentProcessId()) continue;
        const HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, t.th32ThreadID);
        PWSTR name = nullptr;
        if (thread && SUCCEEDED(GetThreadDescription(thread, &name))) n += wcscmp(name, L"Mixbar capture") == 0;
        LocalFree(name);
        if (thread) CloseHandle(thread);
    }
    CloseHandle(all);
    return n;
}

int Cost() {
    audio::CaptureSource source;
    if (!ReadSource(Arg(1), &source)) return 2;
    const double seconds = _wtof(Arg(2).c_str()), keep = Number(L"--keep", 30);
    Store settings;
    settings.Section(L"replay").Set(L"seconds", static_cast<int>(keep));
    Replay replay(settings);
    // Looking at all threads there are costs more than recording does, so the time is taken before that, and
    // begins to count after it.
    double since = 0, cpu = 0;
    const auto begin = [&] {
        cpu = CpuMs();
        since = Ms();
    };
    const auto report = [&](const wchar_t* when) {
        const double used = CpuMs() - cpu, passed = Ms() - since;
        const Usage u = Measure();
        Print(Fmt(L"%-34ls %8.2f ms CPU in %5.1f s = %.4f %% of a core | %2d threads, %d capturing | %4u handles | %6.1f MB private, %6.1f MB in memory",
                  when, used, passed / 1000, used / passed * 100, u.threads, CaptureThreads(), u.handles, u.privateMb, u.workingMb));
        begin();
    };
    {  // Once before counting: what Windows loads for recording stays loaded.
        replay.Start(source);
        Pump(500);
        replay.Stop();
        Pump(1500);
    }
    begin();
    Pump(10000);
    report(L"not running");
    replay.Start(source);
    if (Flag(L"--draw")) {
        std::vector<float> newest(2048);
        std::vector<audio::Column> wave(800);
        const double end = Ms() + seconds * 1000;
        for (double next = Ms(); next < end; next += 1000.0 / 60) {
            Pump(std::max(next - Ms(), 0.0));
            const auto sound = replay.Sound();
            sound->Latest(audio::Now(), newest.data(), newest.size());
            sound->Envelope(audio::Now(), keep, wave.data(), wave.size());
        }
    } else {
        Pump(seconds * 1000);
    }
    report(Flag(L"--draw") ? L"running, drawn 60 times a second" : L"running");
    replay.Stop();
    Pump(1000);
    report(L"the second after stopping");
    Pump(10000);
    report(L"the 10 s after that");
    return 0;
}

bool Heard(const audio::Capture& c) {
    std::vector<float> v(2048);
    c.Sound()->Latest(audio::Now(), v.data(), v.size());
    return std::any_of(v.begin(), v.end(), [](float s) { return s != 0; });
}

int Share() {
    audio::CaptureSource source;
    if (!ReadSource(Arg(1), &source)) return 2;
    int bad = 0;
    const auto expect = [&](const wchar_t* what, int threads, std::initializer_list<const audio::Capture*> users) {
        Pump(600);
        bool ok = CaptureThreads() == threads;
        std::wstring heard;
        for (const audio::Capture* c : users) {
            ok = ok && Heard(*c);
            heard += Heard(*c) ? L" sound" : L" SILENCE";
        }
        bad += !ok;
        Print(Fmt(L"%-5ls %-40ls %d threads%ls", ok ? L"ok" : L"WRONG", what, CaptureThreads(), heard.c_str()));
    };
    auto a = std::make_unique<audio::Capture>(source, 5);
    expect(L"one user", 1, {a.get()});
    auto b = std::make_unique<audio::Capture>(source, 1);
    auto c = std::make_unique<audio::Capture>(source, 300);
    expect(L"two more, of other lengths", 1, {a.get(), b.get(), c.get()});
    a.reset();
    expect(L"the first has gone", 1, {b.get(), c.get()});
    const std::shared_ptr<const audio::Ring> kept = b->Sound();
    const int64_t end = kept->End();
    b.reset();
    c.reset();
    a = std::make_unique<audio::Capture>(source, 5);  // before the old thread has ended
    expect(L"all gone and one come at once", 1, {a.get()});
    // What was held stays readable after its capture.
    audio::Frame f[1000];
    const bool there = kept->End() >= end && kept->Read(end - 1000, f, 1000) == 0 && std::any_of(f, f + 1000, [](audio::Frame v) { return v.left != 0; });
    bad += !there;
    Print(there ? L"ok    the sound of one that has gone" : L"WRONG the sound of one that has gone is not there");
    std::unique_ptr<audio::Capture> d;
    d = std::make_unique<audio::Capture>(audio::CaptureSource{audio::CaptureSource::Kind::Program, {}, 4}, 1, [&] { d.reset(); });
    expect(L"one that ends itself when it is told", 1, {a.get()});
    bad += d != nullptr;
    a.reset();
    expect(L"all gone", 0, {});
    return bad ? 1 : 0;
}

int Cycles() {
    audio::CaptureSource source;
    const int n = std::max(_wtoi(Arg(2).c_str()), 1);
    if (!ReadSource(Arg(1), &source)) return 2;
    Store settings;
    Replay replay(settings);
    const auto report = [](const wchar_t* when) {
        const Usage u = Measure();
        Print(Fmt(L"%-20ls %2d threads, %d capturing | %4u handles | %6.1f MB private", when, u.threads, CaptureThreads(), u.handles, u.privateMb));
    };
    for (int i = 0; i < n; ++i) {
        if (i == 5) report(L"after 5");
        replay.Start(source);
        Pump(i % 3 * 40);  // also before it has got anywhere
        replay.Stop();
        if (i % 2) Pump(30);
    }
    Pump(1500);
    report(Fmt(L"after %d", n).c_str());
    return CaptureThreads() ? 1 : 0;
}

int Draw() {
    const int n = std::max(_wtoi(Arg(1).c_str()), 1);
    for (const double seconds : {1.0, 5.0, 30.0, 300.0}) {
        audio::Ring ring(seconds, 0);
        std::vector<audio::Frame> piece(audio::kRate / 100);
        for (size_t i = 0; i < piece.size(); ++i) piece[i] = {std::sin(static_cast<float>(i)) / 2, std::cos(static_cast<float>(i)) / 2};
        audio::Ticks clock = 0;
        for (; clock < (seconds + 5) * audio::kSecond; clock += audio::kSecond / 100) ring.Append(clock, piece.data(), piece.size(), false);
        std::vector<audio::Column> wave(800);
        std::vector<float> newest(2048);
        double start = Ms();
        for (int i = 0; i < n; ++i) ring.Envelope(clock, seconds, wave.data(), wave.size());
        const double envelope = (Ms() - start) / n;
        start = Ms();
        for (int i = 0; i < n; ++i) ring.Latest(clock, newest.data(), newest.size());
        Print(Fmt(L"%3.0f s: a waveform of 800 columns %.4f ms, the newest 2048 samples %.4f ms", seconds, envelope, (Ms() - start) / n));
    }
    return 0;
}

// ---------------------------------------------------------------- files

struct Wav {
    int rate = 0;
    std::vector<double> left, right;
};

uint32_t U32(const std::vector<uint8_t>& b, size_t at) {
    return b[at] | b[at + 1] << 8 | b[at + 2] << 16 | static_cast<uint32_t>(b[at + 3]) << 24;
}

bool ReadWav(const std::wstring& path, Wav* wav) {
    std::ifstream in(path.c_str(), std::ios::binary);
    const std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), {});
    if (b.size() < 12 || std::memcmp(&b[0], "RIFF", 4) || std::memcmp(&b[8], "WAVE", 4) || U32(b, 4) + 8 != b.size()) return false;
    int channels = 0, bits = 0;
    for (size_t at = 12; at + 8 <= b.size();) {
        const size_t size = U32(b, at + 4), body = at + 8;
        if (body + size > b.size()) return false;
        if (!std::memcmp(&b[at], "fmt ", 4)) {
            channels = b[body + 2];
            wav->rate = static_cast<int>(U32(b, body + 4));
            bits = b[body + 14];
        } else if (!std::memcmp(&b[at], "data", 4)) {
            if (channels != 2 || bits != 24) return false;
            for (size_t i = body; i + 6 <= body + size; i += 6)
                for (int c = 0; c < 2; ++c) {
                    const int v = static_cast<int>(static_cast<uint32_t>(b[i + c * 3]) << 8 | static_cast<uint32_t>(b[i + c * 3 + 1]) << 16 |
                                                   static_cast<uint32_t>(b[i + c * 3 + 2]) << 24) >> 8;
                    (c ? wav->right : wav->left).push_back(v / 8388608.0);
                }
        }
        at = body + size + size % 2;
    }
    return !wav->left.empty();
}

constexpr double kPi = 3.14159265358979323846;

double Db(double v) {
    return v > 0 ? 20 * std::log10(v) : -999;
}

// How much of a sine there is in a stretch of sound, and at what phase counted from the beginning of the file.
std::complex<double> Tone(const std::vector<double>& x, size_t from, size_t count, double hz, int rate) {
    std::complex<double> sum = 0;
    for (size_t i = from; i < from + count; ++i) sum += x[i] * std::polar(1.0, -2 * kPi * std::fmod(hz * static_cast<double>(i) / rate, 1.0));
    return sum * 2.0 / static_cast<double>(count);
}

int Analyse() {
    Wav wav;
    if (!ReadWav(Arg(1), &wav)) {
        Print(L"not a WAV file of two channels and 24 bits");
        return 2;
    }
    const std::vector<double>& x = wav.left;
    const double hz = Number(L"--hz", 1000), db = Number(L"--db", -60), on = Number(L"--on", 0), off = Number(L"--off", 0);
    const size_t step = static_cast<size_t>(wav.rate) / 1000;  // a millisecond is a whole number of periods
    const size_t steps = x.size() / step;
    // Some devices process what they play, and round.
    double apart = 0;
    for (size_t i = 0; i < x.size(); ++i) apart = std::max(apart, std::abs(wav.left[i] - wav.right[i]) * 8388608);
    Print(Fmt(L"%.3f s at %d Hz, left and right at most %.0f steps of 24 bits apart", static_cast<double>(x.size()) / wav.rate, wav.rate, apart));

    std::vector<double> level(steps);
    for (size_t i = 0; i < steps; ++i) level[i] = std::abs(Tone(x, i * step, step, hz, wav.rate));
    const double full = std::pow(10, db / 20), half = full / 2;

    // The moments, in ms, at which the tone passes half its level on the way up and on the way down.
    std::vector<double> rises, falls;
    for (size_t i = 1; i < steps; ++i) {
        const double a = level[i - 1], b = level[i];
        if (a < half && b >= half) rises.push_back(static_cast<double>(i) - 0.5 + (half - a) / (b - a));
        if (a >= half && b < half) falls.push_back(static_cast<double>(i) - 0.5 + (a - half) / (a - b));
    }
    const bool mixed = Flag(L"--mixed");
    const size_t window = mixed ? 1000 : 5;  // ms. The longer, the less of any other sound is taken for the tone
    int bad = !mixed && apart > 2;

    // The steady part of each pulse (its edges take 5 ms), or of the whole.
    std::vector<std::pair<size_t, size_t>> steady;
    if (mixed) steady.push_back({0, steps * step});
    for (size_t i = 0; i < steps && !mixed;) {
        size_t j = i;
        while (j < steps && level[j] >= half) ++j;
        if (j > i + 24) steady.push_back({(i + 8) * step, (j - 8) * step});
        i = j + 1;
    }
    if (steady.empty()) {
        Print(L"no tone");
        return 1;
    }

    // The tone runs on inside tone.exe between the pulses, so one sine has to fit all of them. Its phase in
    // each window of steady tone, against the nominal frequency: the slope is the error of the frequency, and
    // what is left is how far the sound is out of place. A missing sample is 7.5 degrees at 1000 Hz.
    std::vector<std::pair<double, double>> phases;
    double turned = 0, loudest = 0, quietest = 1;
    for (const auto& [from, to] : steady)
        for (size_t i = from; i + window * step <= to; i += window * step) {
            const std::complex<double> t = Tone(x, i, window * step, hz, wav.rate);
            double phase = std::arg(t);
            if (!phases.empty()) phase = turned + std::remainder(phase - turned, 2 * kPi);
            turned = phase;
            phases.push_back({static_cast<double>(i) / wav.rate, phase});
            loudest = std::max(loudest, std::abs(t));
            quietest = std::min(quietest, std::abs(t));
        }
    double st = 0, sp = 0, stt = 0, stp = 0;
    const double n = static_cast<double>(phases.size());
    for (const auto& [t, p] : phases) st += t, sp += p, stt += t * t, stp += t * p;
    const double slope = n > 1 ? (n * stp - st * sp) / (n * stt - st * st) : 0, at0 = (sp - slope * st) / n;
    if (mixed) {
        // What others play has something at this frequency too. Over the whole length it counts least; how much
        // it can be is seen right beside the tone.
        loudest = quietest = std::abs(Tone(x, 0, steps * step, hz, wav.rate));
        const double beside = std::max(std::abs(Tone(x, 0, steps * step, hz - 20, wav.rate)), std::abs(Tone(x, 0, steps * step, hz + 20, wav.rate)));
        Print(Fmt(L"      20 Hz beside the tone there is %.1f dBFS of other sound", Db(beside)));
    }
    double worst = 0;
    for (const auto& [t, p] : phases) worst = std::max(worst, std::abs(p - at0 - slope * t));
    const double found = hz + slope / (2 * kPi);

    // And sample by sample.
    double away = 0;
    const double amplitude = (loudest + quietest) / 2;
    for (const auto& [from, to] : steady)
        for (size_t i = from; i < to; ++i) {
            const double t = static_cast<double>(i) / wav.rate;
            away = std::max(away, std::abs(x[i] - amplitude * std::cos(2 * kPi * std::fmod(hz * t, 1.0) + at0 + slope * t)));
        }

    const bool levelOk = Db(quietest) >= db - (mixed ? 40 : 0.5) && Db(loudest) <= db + 0.5;
    const bool frequencyOk = std::abs(found - hz) < hz / 1000, placeOk = worst * 180 / kPi < (mixed ? 10 : 3);
    const bool samplesOk = mixed || Db(away) < db - 30;
    Print(Fmt(L"%-5ls frequency %.4f Hz", frequencyOk ? L"ok" : L"WRONG", found));
    Print(Fmt(L"%-5ls level %.3f to %.3f dBFS", levelOk ? L"ok" : L"WRONG", Db(quietest), Db(loudest)));
    Print(Fmt(L"%-5ls in place: the phase is at most %.3f degrees off, over %.1f s of tone in %zu pieces", placeOk ? L"ok" : L"WRONG",
              worst * 180 / kPi, n * static_cast<double>(window) / 1000, steady.size()));
    if (!mixed) Print(Fmt(L"%-5ls no sample is further from the sine than %.1f dBFS", samplesOk ? L"ok" : L"WRONG", Db(away)));
    bad += !levelOk + !frequencyOk + !placeOk + !samplesOk;

    if (on > 0) {
        double out = 0, width = 0;
        for (size_t i = 0; i < rises.size(); ++i) out = std::max(out, std::abs(rises[i] - rises[0] - static_cast<double>(i) * (on + off)));
        for (const double fall : falls) {
            const auto rise = std::lower_bound(rises.begin(), rises.end(), fall);
            if (rise != rises.begin()) width = std::max(width, std::abs(fall - *(rise - 1) - (on - 5)));
        }
        const size_t expected = static_cast<size_t>(static_cast<double>(steps) / (on + off));
        const bool ok = out <= 10 && width <= 10 && rises.size() + 1 >= expected;
        bad += !ok;
        Print(Fmt(L"%-5ls %zu pulses, the furthest %.2f ms from where the first puts it, their length at most %.2f ms off", ok ? L"ok" : L"WRONG",
                  rises.size(), out, width));
    }
    if (const double other = Number(L"--not", 0); other > 0) {
        double most = 0;
        for (const auto& [from, to] : steady) most = std::max(most, std::abs(Tone(x, from, (to - from) / step * step, other, wav.rate)));
        bad += Db(most) > -110;
        Print(Fmt(L"%-5ls %.0f Hz: %.1f dBFS", Db(most) > -110 ? L"WRONG" : L"ok", other, Db(most)));
    }
    return bad ? 1 : 0;
}

int Overlap() {
    Wav before;
    if (!ReadWav(Arg(1), &before)) return 2;
    int bad = 0;
    for (size_t f = 2; f < g_args.size(); ++f) {
        Wav now;
        if (!ReadWav(Arg(f), &now)) return 2;
        // Where the later file begins in the earlier one: a pulsed tone repeats, so try the places that fit and
        // take the one where everything is the same.
        const size_t most = before.left.size();
        size_t shift = 0;
        bool same = false;
        for (; shift < most && !same; ++shift) {
            const size_t n = std::min(before.left.size() - shift, now.left.size());
            if (n < static_cast<size_t>(now.rate)) break;
            same = std::equal(now.left.begin(), now.left.begin() + static_cast<ptrdiff_t>(n), before.left.begin() + static_cast<ptrdiff_t>(shift));
            if (same) break;
        }
        bad += !same;
        if (same)
            Print(Fmt(L"ok    %zu is %zu by %.1f ms later; %zu samples in common, all identical", f, f - 1,
                      static_cast<double>(shift) * 1000 / now.rate, std::min(before.left.size() - shift, now.left.size())));
        else Print(Fmt(L"WRONG %zu is not %zu going on", f, f - 1));
        before = std::move(now);
    }
    return bad ? 1 : 0;
}

// ---------------------------------------------------------------- another program that wants the device

int Exclusive() {
    std::wstring id;
    for (const audio::OutputDevice& d : audio::ListOutputs())
        if (!d.roles && d.id.find(Arg(1)) != std::wstring::npos) id = d.id;
    if (Arg(1).empty() || id.empty()) {
        Print(L"no such device, or it is a default one");
        return 2;
    }
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&devices));
    if (FAILED(hr) || FAILED(hr = devices->GetDevice(id.c_str(), &device))) return 1;
    for (const int bits : {16, 24, 32}) {
        ComPtr<IAudioClient> client;
        ComPtr<IAudioRenderClient> render;
        if (FAILED(hr = device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(client.GetAddressOf())))) break;
        WAVEFORMATEXTENSIBLE w{};
        w.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        w.Format.nChannels = 2;
        w.Format.nSamplesPerSec = 48000;
        w.Format.wBitsPerSample = static_cast<WORD>(bits);
        w.Format.nBlockAlign = static_cast<WORD>(bits / 4);
        w.Format.nAvgBytesPerSec = 48000u * w.Format.nBlockAlign;
        w.Format.cbSize = 22;
        w.Samples.wValidBitsPerSample = static_cast<WORD>(bits);
        w.dwChannelMask = 3;
        w.SubFormat = {1, 0, 0x10, {0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71}};
        REFERENCE_TIME period = 0;
        client->GetDevicePeriod(&period, nullptr);
        UINT32 size = 0;
        BYTE* data = nullptr;
        if (FAILED(hr = client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, 0, period * 4, 0, &w.Format, nullptr))) continue;
        if (FAILED(hr = client->GetBufferSize(&size)) || FAILED(hr = client->GetService(IID_PPV_ARGS(&render))) ||
            FAILED(hr = render->GetBuffer(size, &data)) || FAILED(hr = render->ReleaseBuffer(size, AUDCLNT_BUFFERFLAGS_SILENT)) ||
            FAILED(hr = client->Start()))
            break;
        Print(L"the device is ours");
        for (const double end = Ms() + _wtof(Arg(2).c_str()) * 1000; Ms() < end; Sleep(5)) {
            UINT32 queued = 0;
            if (FAILED(client->GetCurrentPadding(&queued))) break;
            if (queued < size && SUCCEEDED(render->GetBuffer(size - queued, &data))) render->ReleaseBuffer(size - queued, AUDCLNT_BUFFERFLAGS_SILENT);
        }
        client->Stop();
        Print(L"and is given back");
        return 0;
    }
    Print(Fmt(L"could not take it: 0x%08X", static_cast<unsigned>(hr)));
    return 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    g_args.assign(argv + 1, argv + argc);
    SetConsoleOutputCP(CP_UTF8);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ui_thread::Init();
    int rc = 2;
    if (Arg(0) == L"save") rc = Save();
    else if (Arg(0) == L"cost") rc = Cost();
    else if (Arg(0) == L"share") rc = Share();
    else if (Arg(0) == L"cycles") rc = Cycles();
    else if (Arg(0) == L"draw") rc = Draw();
    else if (Arg(0) == L"analyse") rc = Analyse();
    else if (Arg(0) == L"overlap") rc = Overlap();
    else if (Arg(0) == L"exclusive") rc = Exclusive();
    if (rc == 2) Print(L"see the top of tools/record/record.cpp");
    ui_thread::Shutdown();
    CoUninitialize();
    return rc;
}
