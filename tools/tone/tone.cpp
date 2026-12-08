// tone: plays a quiet sine, so that checks have a program of their own to find, mute and record.
//
//   tone [--seconds 5] [--db -60] [--hz 440] [--on ms --off ms] [--device <part of its id>]
//        [--streams N] [--window | --visible-window] [--helper <program>]
//
//   --db         peak level in dBFS. Above -50 is refused: somebody may be listening to this computer.
//   --on, --off  a pulsed tone
//   --streams    this many tones at once, each in a session of its own (as a program with several
//                kinds of sound has in the volume mixer)
//   --window     a top-level window that is never shown, to stand for the program
//   --visible-window  the same but shown, which makes it a program with a window in Mixbar's eyes.
//                Refused on the desktop people look at: use tools\run-hidden.ps1.
//   --helper     plays nothing itself and starts this program (a copy of tone, say) with the same level
//                and length, without a window: the way a browser plays through a helper
//   --say-when   prints "heard <from> <to>" at the end: when the first stream came out of the device, in
//                milliseconds of QueryPerformanceCounter, which is the same clock for every process. And
//                "slipped <ms>" if it was interrupted, so that what came after was later than it should be
//
// Windows knows a program by its executable, so a copy of tone.exe under another name is another program.
// Prints "pid N", and "window 0xN" if it has one, before it starts to play.

#include <windows.h>

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

constexpr double kLoudestDb = -50, kPi = 3.14159265358979323846;

struct Options {
    double seconds = 5, db = -60, hz = 440, onMs = 0, offMs = 0;
    int streams = 1;
    bool window = false, visible = false, sayWhen = false;
    std::wstring device, helper;
};

struct Stream {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    UINT32 frames = 0;
    unsigned long long position = 0;  // in frames since the start
};

constexpr int kRate = 48000, kChannels = 2;

int Fail(const wchar_t* what, HRESULT hr) {
    fwprintf(stderr, L"tone: %ls failed (0x%08X)\n", what, static_cast<unsigned>(hr));
    return 1;
}

HRESULT FindDevice(const std::wstring& part, ComPtr<IMMDevice>* out) {
    ComPtr<IMMDeviceEnumerator> all;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&all));
    if (FAILED(hr)) return hr;
    if (part.empty()) return all->GetDefaultAudioEndpoint(eRender, eConsole, out->ReleaseAndGetAddressOf());
    ComPtr<IMMDeviceCollection> active;
    UINT count = 0;
    if (FAILED(hr = all->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &active)) || FAILED(hr = active->GetCount(&count))) return hr;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> d;
        LPWSTR id = nullptr;
        if (FAILED(active->Item(i, &d)) || FAILED(d->GetId(&id))) continue;
        const bool match = std::wstring(id).find(part) != std::wstring::npos;
        CoTaskMemFree(id);
        if (match) {
            *out = d;
            return S_OK;
        }
    }
    return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}

HRESULT OpenStream(IMMDevice* device, int index, Stream* s) {
    HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
                                  reinterpret_cast<void**>(s->client.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) return hr;
    WAVEFORMATEX f{};
    f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    f.nChannels = kChannels;
    f.nSamplesPerSec = kRate;
    f.wBitsPerSample = 32;
    f.nBlockAlign = kChannels * 4;
    f.nAvgBytesPerSec = kRate * f.nBlockAlign;
    // The first stream goes into the program's default session, the others into sessions named by a
    // number of their own, always the same ones, because Windows remembers volumes by it.
    GUID session = {0x7d3a1c00, 0x52be, 0x4f19, {0x8a, 0x10, 0x3e, 0x96, 0x0b, 0xd4, 0x27, static_cast<BYTE>(index)}};
    hr = s->client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                               10000000 /* 1 s, for when every processor is taken */, 0, &f, index ? &session : nullptr);
    if (FAILED(hr) || FAILED(hr = s->client->GetBufferSize(&s->frames)) || FAILED(hr = s->client->GetService(IID_PPV_ARGS(&s->render))))
        return hr;
    return S_OK;
}

// How loud the tone is at this moment, 0 to 1: pulses have edges of 5 ms, and so have the beginning and
// the end, because a tone that starts at full level clicks, and a click is loud.
double Envelope(const Options& o, double ms) {
    constexpr double kEdge = 5;
    const double end = o.seconds * 1000;
    double gain = std::min({1.0, ms / kEdge, std::max(0.0, end - ms) / kEdge});
    if (o.onMs > 0 && o.offMs > 0) {
        const double t = std::fmod(ms, o.onMs + o.offMs);
        gain = std::min(gain, t < o.onMs ? std::min({1.0, t / kEdge, (o.onMs - t) / kEdge}) : 0.0);
    }
    return gain;
}

HRESULT Fill(const Options& o, Stream* s) {
    UINT32 queued = 0;
    HRESULT hr = s->client->GetCurrentPadding(&queued);
    if (FAILED(hr)) return hr;
    const UINT32 room = s->frames - queued;
    if (!room) return S_OK;
    BYTE* data = nullptr;
    if (FAILED(hr = s->render->GetBuffer(room, &data))) return hr;
    auto* out = reinterpret_cast<float*>(data);
    const double peak = std::pow(10.0, o.db / 20);
    for (UINT32 i = 0; i < room; ++i, ++s->position) {
        const double t = static_cast<double>(s->position) / kRate;
        const auto v = static_cast<float>(peak * Envelope(o, t * 1000) * std::sin(2 * kPi * o.hz * t));
        for (int c = 0; c < kChannels; ++c) *out++ = v;
    }
    return s->render->ReleaseBuffer(room, 0);
}

// When a stream comes out of the device, by the device's own account.
class Heard {
public:
    explicit Heard(const Stream& s) {
        if (FAILED(s.client->GetService(IID_PPV_ARGS(&clock_))) || FAILED(clock_->GetFrequency(&perSecond_))) clock_.Reset();
    }
    void Look() {
        UINT64 position = 0, at = 0;  // `at` in units of 100 ns
        if (!clock_ || FAILED(clock_->GetPosition(&position, &at)) || !position) return;
        played_ = position * 1000.0 / perSecond_;
        const double from = at / 10000.0 - played_;
        if (!from_) from_ = from;
        slipped_ = std::max(slipped_, from - from_);
    }
    void Print(const Options& o) const {
        wprintf(L"heard %.1f %.1f\n", from_, from_ + std::min(played_, o.seconds * 1000));
        if (slipped_ > 10) wprintf(L"slipped %.1f\n", slipped_);
    }

private:
    ComPtr<IAudioClock> clock_;
    UINT64 perSecond_ = 1;
    double from_ = 0, played_ = 0, slipped_ = 0;
};

// Whether this process is on the desktop people look at.
bool OnTheUsersDesktop() {
    wchar_t name[64] = {};
    GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, name, sizeof(name), nullptr);
    return _wcsicmp(name, L"Default") == 0;
}

HWND MakeWindow(bool visible) {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Tone.Window";
    RegisterClassExW(&wc);
    return CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"tone", WS_POPUP | (visible ? WS_VISIBLE : 0), 0, 0, 100, 100, nullptr,
                           nullptr, wc.hInstance, nullptr);
}

// Waits, keeping the window answering.
void Pump(DWORD ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    for (ULONGLONG now = GetTickCount64(); now < end; now = GetTickCount64()) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(end - now), QS_ALLINPUT);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
}

int RunHelper(const Options& o) {
    wchar_t tail[128];
    swprintf_s(tail, L" --seconds %.3f --db %.1f --hz %.1f", o.seconds, o.db, o.hz);
    std::wstring line = L"\"" + o.helper + L"\"" + tail;
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return Fail(L"starting the helper", HRESULT_FROM_WIN32(GetLastError()));
    wprintf(L"helper %u\n", pi.dwProcessId);
    fflush(stdout);
    while (WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) Pump(50);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}

bool Read(int argc, wchar_t** argv, Options* o) {
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        if (a == L"--window") o->window = true;
        else if (a == L"--visible-window") o->window = o->visible = true;
        else if (a == L"--say-when") o->sayWhen = true;
        else if (i + 1 >= argc) return false;
        else if (a == L"--seconds") o->seconds = _wtof(argv[++i]);
        else if (a == L"--db") o->db = _wtof(argv[++i]);
        else if (a == L"--hz") o->hz = _wtof(argv[++i]);
        else if (a == L"--on") o->onMs = _wtof(argv[++i]);
        else if (a == L"--off") o->offMs = _wtof(argv[++i]);
        else if (a == L"--streams") o->streams = std::clamp(_wtoi(argv[++i]), 1, 16);
        else if (a == L"--device") o->device = argv[++i];
        else if (a == L"--helper") o->helper = argv[++i];
        else return false;
    }
    return o->seconds > 0 && o->hz > 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Options o;
    if (!Read(argc, argv, &o)) {
        fwprintf(stderr, L"usage: tone [--seconds 5] [--db -60] [--hz 440] [--on ms --off ms] [--device id] [--streams N]\n"
                         L"            [--window | --visible-window] [--helper program] [--say-when]\n");
        return 2;
    }
    // Several streams add up.
    const double loudest = o.db + 20 * std::log10(static_cast<double>(o.streams));
    if (!(loudest <= kLoudestDb)) {
        fwprintf(stderr, L"tone: %.1f dBFS is louder than %.0f, the most it plays\n", loudest, kLoudestDb);
        return 2;
    }
    if (o.visible && OnTheUsersDesktop()) {
        fwprintf(stderr, L"tone: no windows on this desktop; start it through tools\\run-hidden.ps1\n");
        return 2;
    }

    wprintf(L"pid %u\n", GetCurrentProcessId());
    if (o.window) wprintf(L"window 0x%llX\n", static_cast<unsigned long long>(reinterpret_cast<ULONG_PTR>(MakeWindow(o.visible))));
    fflush(stdout);
    if (!o.helper.empty()) return RunHelper(o);

    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) return Fail(L"CoInitializeEx", hr);
    {
        ComPtr<IMMDevice> device;
        if (FAILED(hr = FindDevice(o.device, &device))) return Fail(L"finding the output device", hr);
        std::vector<Stream> streams(static_cast<size_t>(o.streams));
        for (int i = 0; i < o.streams; ++i) {
            if (FAILED(hr = OpenStream(device.Get(), i, &streams[i]))) return Fail(L"opening the stream", hr);
            if (FAILED(hr = Fill(o, &streams[i]))) return Fail(L"playing", hr);
        }
        for (Stream& s : streams) s.client->Start();
        const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(o.seconds * 1000);
        Heard heard(streams[0]);
        for (ULONGLONG now = GetTickCount64(); now < end; now = GetTickCount64()) {
            Pump(static_cast<DWORD>(std::min<ULONGLONG>(40, end - now)));
            for (Stream& s : streams)
                if (FAILED(hr = Fill(o, &s))) return Fail(L"playing", hr);
            heard.Look();
        }
        for (Stream& s : streams) s.client->Stop();
        if (o.sayWhen) heard.Print(o);
        fflush(stdout);
    }
    CoUninitialize();
    return 0;
}
