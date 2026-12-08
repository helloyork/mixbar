#include "audio/capture.h"

#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <audiopolicy.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <vector>

#include "audio/background.h"
#include "audio/devices.h"
#include "core/log.h"
#include "core/ui_thread.h"

namespace mixbar::audio {

using Microsoft::WRL::ComPtr;

namespace {

constexpr DWORD kProgramsSince = 19041;  // Windows 10 2004

// What Windows may collect before we come for it. A program's sound is kept for some 20 ms whatever one asks
// for, so for that everything depends on this thread being on time.
constexpr REFERENCE_TIME kBuffer = kSecond;
constexpr DWORD kActivationMs = 5000;

// Recording a device makes Windows list a session for us in its volume mixer, as if we played. Its volume and
// mute apply to what we get: muted, we would record silence. So it is a session apart from any other
// Mixbar may have, not shown, not remembered, and put right when somebody turns it down all the same.
const GUID kSession = {0x2f4e8b16, 0x6a0d, 0x4c37, {0x95, 0x1e, 0xd0, 0x73, 0xb8, 0x2c, 0x4f, 0xa9}};
constexpr DWORD kSessionFlags =
    AUDCLNT_STREAMFLAGS_NOPERSIST | AUDCLNT_SESSIONFLAGS_DISPLAY_HIDE | AUDCLNT_SESSIONFLAGS_EXPIREWHENUNOWNED;
// Tells our own changes of it from other programs'.
const GUID kEventContext = {0x83b5d0c2, 0x1f69, 0x4ea4, {0xa7, 0x38, 0x5b, 0x9e, 0x06, 0xcd, 0x71, 0x4b}};

using Rings = std::vector<std::shared_ptr<Ring>>;

WAVEFORMATEX Format() {
    WAVEFORMATEX f{};
    f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    f.nChannels = 2;
    f.nSamplesPerSec = kRate;
    f.wBitsPerSample = 32;
    f.nBlockAlign = sizeof(Frame);
    f.nAvgBytesPerSec = kRate * sizeof(Frame);
    return f;
}

// A function of a system DLL that is loaded when it is first needed: most of the time Mixbar records nothing,
// and then does without these. The DLL stays loaded. Null if there is no such function.
template <typename Function>
Function* FromSystem(const wchar_t* dll, const char* name) {
    const HMODULE module = LoadLibraryExW(dll, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return module ? reinterpret_cast<Function*>(reinterpret_cast<void*>(GetProcAddress(module, name))) : nullptr;
}

// While it exists, the thread that made it comes before everything but other sound.
class SoundPriority {
public:
    SoundPriority() {
        static const auto set = FromSystem<decltype(AvSetMmThreadCharacteristicsW)>(L"avrt.dll", "AvSetMmThreadCharacteristicsW");
        DWORD task = 0;
        if (set) priority_ = set(L"Pro Audio", &task);
    }
    ~SoundPriority() {
        static const auto revert = FromSystem<decltype(AvRevertMmThreadCharacteristics)>(L"avrt.dll", "AvRevertMmThreadCharacteristics");
        if (priority_ && revert) revert(priority_);
    }
    SoundPriority(const SoundPriority&) = delete;

private:
    HANDLE priority_ = nullptr;
};

DWORD WindowsBuild() {
    static const DWORD build = [] {
        OSVERSIONINFOW v{sizeof(v)};
        using Get = LONG(WINAPI*)(OSVERSIONINFOW*);
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        // GetVersionEx answers with what the manifest claims to know.
        const auto get = ntdll ? reinterpret_cast<Get>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion"))) : nullptr;
        return get && get(&v) == 0 ? v.dwBuildNumber : 0;
    }();
    return build;
}

// Writing a line can take as long as a virus scanner likes, and a capturing thread does not have that long.
void LogLater(std::wstring line) {
    RunInBackground([line = std::move(line)] { Log(L"%ls", line.c_str()); });
}

// ---------------------------------------------------------------- what Windows calls

class VolumeListener : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                           IAudioSessionEvents> {
public:
    explicit VolumeListener(std::function<void()> changed) : changed_(std::move(changed)) {}

    IFACEMETHODIMP OnSimpleVolumeChanged(float, BOOL, LPCGUID context) override {
        if (!context || *context != kEventContext) changed_();
        return S_OK;
    }
    IFACEMETHODIMP OnChannelVolumeChanged(DWORD, float*, DWORD, LPCGUID) override { return S_OK; }
    IFACEMETHODIMP OnDisplayNameChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    IFACEMETHODIMP OnIconPathChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    IFACEMETHODIMP OnGroupingParamChanged(LPCGUID, LPCGUID) override { return S_OK; }
    IFACEMETHODIMP OnStateChanged(AudioSessionState) override { return S_OK; }
    IFACEMETHODIMP OnSessionDisconnected(AudioSessionDisconnectReason) override { return S_OK; }  // the stream says so itself

private:
    const std::function<void()> changed_;
};

// Signals an event of its own, so that an activation that outlasts our patience finds it still there.
class Activation : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                       Microsoft::WRL::FtmBase, IActivateAudioInterfaceCompletionHandler> {
public:
    ~Activation() override { CloseHandle(done_); }
    IFACEMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation*) override {
        SetEvent(done_);
        return S_OK;
    }
    bool Wait() const { return WaitForSingleObject(done_, kActivationMs) == WAIT_OBJECT_0; }

private:
    const HANDLE done_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
};

HRESULT ActivateProgram(DWORD pid, ComPtr<IAudioClient>* client) {
    AUDIOCLIENT_ACTIVATION_PARAMS params{};
    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.TargetProcessId = pid;
    params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
    PROPVARIANT blob{};
    blob.vt = VT_BLOB;
    blob.blob.cbSize = sizeof(params);
    blob.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
    static const auto activate = FromSystem<decltype(ActivateAudioInterfaceAsync)>(L"mmdevapi.dll", "ActivateAudioInterfaceAsync");
    if (!activate) return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
    const ComPtr<Activation> activation = Microsoft::WRL::Make<Activation>();
    ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
    if (!activation) return E_OUTOFMEMORY;
    HRESULT hr = activate(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &blob, activation.Get(), &operation);
    if (FAILED(hr)) return hr;
    if (!activation->Wait()) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    HRESULT result = E_FAIL;
    ComPtr<IUnknown> made;
    if (FAILED(hr = operation->GetActivateResult(&result, &made))) return hr;
    return FAILED(result) ? result : made.As(client);
}

// ---------------------------------------------------------------- a stream

// The source while it is open. On the capturing thread only.
class Stream {
public:
    Stream() = default;
    Stream(const Stream&) = delete;
    ~Stream() { Close(); }

    // `volumeChanged` is called on a thread of the system's when somebody else changes our session.
    HRESULT Open(const CaptureSource& source, std::function<void()> volumeChanged);
    void Close();
    bool IsOpen() const { return capture_ != nullptr; }

    HANDLE Ready() const { return ready_; }  // signalled when there is sound, and when the stream has broken
    const std::wstring& Device() const { return device_; }

    // Hands what has come to the rings. An error means that the stream is of no more use.
    HRESULT Drain(const Rings& rings);

    bool AtFullVolume() const;
    void SetFullVolume();

private:
    HRESULT OpenDevice(const CaptureSource& source);
    HRESULT Initialize(DWORD flags, const GUID* session);

    HANDLE ready_ = nullptr;
    std::wstring device_;
    ComPtr<IAudioClient> client_;
    ComPtr<IAudioCaptureClient> capture_;
    ComPtr<ISimpleAudioVolume> volume_;  // of our session; null for a program, which makes none
    ComPtr<IAudioSessionControl> control_;
    ComPtr<VolumeListener> listener_;
    bool program_ = false;
    bool first_ = true;   // nothing has come yet since it was opened
    Ticks expected_ = 0;  // when the next piece should begin
};

HRESULT FindDevice(const CaptureSource& source, ComPtr<IMMDevice>* device, std::wstring* id) {
    ComPtr<IMMDeviceEnumerator> devices;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&devices));
    if (FAILED(hr)) return hr;
    IMMDevice** found = device->ReleaseAndGetAddressOf();
    hr = source.kind == CaptureSource::Kind::DefaultOutput ? devices->GetDefaultAudioEndpoint(eRender, eConsole, found)
                                                           : devices->GetDevice(source.device.c_str(), found);
    if (FAILED(hr)) return hr;
    DWORD state = 0;
    if (FAILED(hr = (*device)->GetState(&state))) return hr;
    if (state != DEVICE_STATE_ACTIVE) return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);  // Windows remembers devices that are gone
    PWSTR text = nullptr;
    if (FAILED(hr = (*device)->GetId(&text))) return hr;
    *id = text;
    CoTaskMemFree(text);
    return S_OK;
}

HRESULT Stream::Initialize(DWORD flags, const GUID* session) {
    const WAVEFORMATEX format = Format();
    HRESULT hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                     AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                                         AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY | flags,
                                     kBuffer, 0, &format, session);
    if (FAILED(hr)) return hr;
    ready_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!ready_) return HRESULT_FROM_WIN32(GetLastError());
    if (FAILED(hr = client_->SetEventHandle(ready_))) return hr;
    return client_->GetService(IID_PPV_ARGS(&capture_));
}

HRESULT Stream::OpenDevice(const CaptureSource& source) {
    ComPtr<IMMDevice> device;
    HRESULT hr = FindDevice(source, &device, &device_);
    if (FAILED(hr)) return hr;
    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
                          reinterpret_cast<void**>(client_.ReleaseAndGetAddressOf()));
    return FAILED(hr) ? hr : Initialize(kSessionFlags, &kSession);
}

HRESULT Stream::Open(const CaptureSource& source, std::function<void()> volumeChanged) {
    Close();
    program_ = source.kind == CaptureSource::Kind::Program;
    HRESULT hr = S_OK;
    if (program_) {
        hr = ActivateProgram(source.pid, &client_);
        if (SUCCEEDED(hr)) hr = Initialize(0, nullptr);
    } else {
        hr = OpenDevice(source);
        // Listen first and set it right afterwards, so that no change falls in between.
        if (SUCCEEDED(hr) && SUCCEEDED(client_->GetService(IID_PPV_ARGS(&volume_))) &&
            SUCCEEDED(client_->GetService(IID_PPV_ARGS(&control_)))) {
            listener_ = Microsoft::WRL::Make<VolumeListener>(std::move(volumeChanged));
            if (listener_ && FAILED(control_->RegisterAudioSessionNotification(listener_.Get()))) listener_.Reset();
        }
        SetFullVolume();
    }
    if (SUCCEEDED(hr)) hr = client_->Start();
    if (FAILED(hr)) Close();
    return hr;
}

void Stream::Close() {
    if (listener_) control_->UnregisterAudioSessionNotification(listener_.Get());
    if (capture_) client_->Stop();
    listener_.Reset();
    control_.Reset();
    volume_.Reset();
    capture_.Reset();
    client_.Reset();
    if (ready_) CloseHandle(ready_);
    ready_ = nullptr;
    device_.clear();
    first_ = true;
}

bool Stream::AtFullVolume() const {
    BOOL muted = FALSE;
    float volume = 1;
    if (!volume_ || FAILED(volume_->GetMute(&muted)) || FAILED(volume_->GetMasterVolume(&volume))) return true;
    return !muted && volume >= 0.999f;
}

void Stream::SetFullVolume() {
    if (!volume_) return;
    volume_->SetMasterVolume(1.0f, &kEventContext);
    volume_->SetMute(FALSE, &kEventContext);
}

HRESULT Stream::Drain(const Rings& rings) {
    for (;;) {
        UINT32 count = 0;
        HRESULT hr = capture_->GetNextPacketSize(&count);
        if (FAILED(hr)) return hr;
        if (!count) return S_OK;
        BYTE* data = nullptr;
        DWORD flags = 0;
        UINT64 stamp = 0;
        hr = capture_->GetBuffer(&data, &count, &flags, nullptr, &stamp);
        if (FAILED(hr)) return hr;
        if (hr == AUDCLNT_S_BUFFER_EMPTY) return S_OK;
        Ticks at = static_cast<Ticks>(stamp);
        if (flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) at = first_ ? Now() : expected_;
        // The recording of a program has holes that nothing but the times of the pieces tells about, whenever it
        // begins or stops playing something; these times are exact to the tick otherwise.
        const bool broken = first_ || program_ || (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY);
        const Frame* frames = flags & AUDCLNT_BUFFERFLAGS_SILENT ? nullptr : reinterpret_cast<const Frame*>(data);
        for (const std::shared_ptr<Ring>& ring : rings) ring->Append(at, frames, count, broken);
        if (FAILED(hr = capture_->ReleaseBuffer(count))) return hr;
        first_ = false;
        expected_ = at + static_cast<Ticks>(count) * kSecond / kRate;
    }
}

CaptureState::Kind Describe(HRESULT hr) {
    if (hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) || hr == AUDCLNT_E_DEVICE_INVALIDATED) return CaptureState::Kind::NoDevice;
    return hr == AUDCLNT_E_DEVICE_IN_USE ? CaptureState::Kind::InUse : CaptureState::Kind::Failed;
}

// ---------------------------------------------------------------- the threads there are

// Never destroyed: a thread may be on its last steps when the program ends.
struct Threads {
    std::mutex lock;
    std::condition_variable ended;
    int running = 0;
};
Threads& AllThreads() {
    static Threads* const threads = new Threads;
    return *threads;
}

}  // namespace

Ticks Now() {
    static const int64_t frequency = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f.QuadPart;
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart / frequency * kSecond + t.QuadPart % frequency * kSecond / frequency;
}

bool Patience::Take(Ticks now) {
    if (left_ < kTimes) {
        const int64_t regained = std::min<int64_t>((now - since_) / kRegain, kTimes - left_);
        left_ += static_cast<int>(regained);
        since_ += regained * kRegain;
    }
    if (left_ == kTimes) since_ = now;
    if (!left_) return false;
    --left_;
    return true;
}

DWORD RetryDelay(int failures) {
    if (failures <= 1) return 0;  // another device or format: what was there before is simply no longer right
    return std::min<DWORD>(100u << std::min(failures - 2, 5), 2000);
}

// ---------------------------------------------------------------- one source and its thread

struct Capture::Engine : std::enable_shared_from_this<Engine> {
    enum Mark : unsigned { kDevices = 1, kVolume = 2 };

    explicit Engine(const CaptureSource& s) : source(s) {}
    ~Engine() {
        delete next.load();
        CloseHandle(wake);
    }

    const CaptureSource source;

    // UI thread only.
    std::vector<Capture*> users;
    Rings given;  // what the thread has been told to fill
    CaptureState state;

    // Between the two. The thread takes what is new without ever waiting for the UI thread, which the system
    // may have stopped anywhere.
    const HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::atomic<Rings*> next = nullptr;
    std::atomic<bool> stop = false;
    std::atomic<unsigned> marks = 0;  // from the system's threads

    static std::vector<std::weak_ptr<Engine>>& All() {  // UI thread only
        static std::vector<std::weak_ptr<Engine>> all;
        return all;
    }

    static std::shared_ptr<Engine> For(const CaptureSource& source) {
        auto& all = All();
        std::erase_if(all, [](const std::weak_ptr<Engine>& e) {
            const auto engine = e.lock();
            return !engine || engine->users.empty();
        });
        for (const auto& e : all)
            if (const auto engine = e.lock(); engine && engine->source == source) return engine;
        auto engine = std::make_shared<Engine>(source);
        all.push_back(engine);
        return engine;
    }

    void Give() {
        delete next.exchange(new Rings(given));
        SetEvent(wake);
    }

    void Add(Capture* user, std::shared_ptr<Ring> ring) {
        users.push_back(user);
        given.push_back(std::move(ring));
        Give();
        if (users.size() == 1) StartThread();
    }

    void Remove(Capture* user) {
        const auto at = std::find(users.begin(), users.end(), user);
        given.erase(given.begin() + (at - users.begin()));
        users.erase(at);
        if (users.empty()) stop = true;
        Give();
    }

    void StartThread() {
        {
            std::lock_guard<std::mutex> hold(AllThreads().lock);
            ++AllThreads().running;
        }
        auto* param = new std::shared_ptr<Engine>(shared_from_this());
        const HANDLE thread = CreateThread(nullptr, 0, ThreadMain, param, 0, nullptr);
        if (thread) {
            CloseHandle(thread);
            return;
        }
        state.kind = CaptureState::Kind::Failed;
        state.error = HRESULT_FROM_WIN32(GetLastError());
        delete param;
        ThreadEnded();
    }

    static void ThreadEnded() {
        std::lock_guard<std::mutex> hold(AllThreads().lock);
        --AllThreads().running;
        AllThreads().ended.notify_all();
    }

    static DWORD WINAPI ThreadMain(void* param) {
        std::unique_ptr<std::shared_ptr<Engine>> engine(static_cast<std::shared_ptr<Engine>*>(param));
        SetThreadDescription(GetCurrentThread(), L"Mixbar capture");
        {
            const SoundPriority priority;  // see kBuffer
            const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            (*engine)->Run();
            engine.reset();
            if (SUCCEEDED(com)) CoUninitialize();
        }
        ThreadEnded();
        return 0;
    }

    std::function<void()> Marker(unsigned mark) {
        return [weak = weak_from_this(), mark] {
            if (const auto engine = weak.lock()) {
                engine->marks.fetch_or(mark);
                SetEvent(engine->wake);
            }
        };
    }

    void Tell(const CaptureState& now) {
        ui_thread::Post([self = shared_from_this(), now] {
            self->state = now;
            // Any of the calls may destroy any of the users.
            for (Capture* user : std::vector<Capture*>(self->users)) {
                if (std::find(self->users.begin(), self->users.end(), user) == self->users.end() || !user->changed_) continue;
                const auto call = user->changed_;
                call();
            }
        });
    }

    void Run();
};

void Capture::Engine::Run() {
    const bool program = source.kind == CaptureSource::Kind::Program;
    if (program && WindowsBuild() < kProgramsSince) {
        CaptureState unsupported;
        unsupported.kind = CaptureState::Kind::Unsupported;
        Tell(unsupported);
        while (!stop) WaitForSingleObject(wake, INFINITE);
        return;
    }

    // Listening starts before the default device is looked up, so that no change falls in between.
    std::unique_ptr<DeviceEvents> events;
    if (!program) events = DeviceEvents::Register([mark = Marker(kDevices)](DeviceEvents::What) { mark(); });
    HANDLE process = program ? OpenProcess(SYNCHRONIZE, FALSE, source.pid) : nullptr;

    Stream stream;
    std::unique_ptr<const Rings> rings = std::make_unique<const Rings>();
    CaptureState told, now;
    now.ended = program && !process && GetLastError() == ERROR_INVALID_PARAMETER;
    Patience patience;
    int failures = 0;
    Ticks opened = 0;
    while (!stop) {
        if (const Rings* r = next.exchange(nullptr)) rings.reset(r);
        const unsigned marked = marks.exchange(0);

        if ((marked & kDevices) && stream.IsOpen() && source.kind == CaptureSource::Kind::DefaultOutput) {
            ComPtr<IMMDevice> device;
            std::wstring id;
            if (SUCCEEDED(FindDevice(source, &device, &id)) && id != stream.Device()) {
                stream.Drain(*rings);  // what the old one still has
                stream.Close();
                failures = 0;
            }
        }
        if ((marked & kVolume) && stream.IsOpen()) {
            now.silenced = !stream.AtFullVolume();
            if (now.silenced && patience.Take(Now())) {
                stream.SetFullVolume();
                now.silenced = false;
            }
        }

        if (!stream.IsOpen()) {
            const HRESULT hr = stream.Open(source, Marker(kVolume));
            now.kind = SUCCEEDED(hr) ? CaptureState::Kind::Recording : Describe(hr);
            now.error = SUCCEEDED(hr) ? S_OK : hr;
            now.device = stream.Device();
            now.silenced = false;
            if (SUCCEEDED(hr)) opened = Now();
            else ++failures;
        }
        if (now != told) {
            if (now.kind != told.kind || now.device != told.device || now.silenced != told.silenced)
                LogLater(Fmt(L"capture of %ls: %ls%ls (0x%08X)", program ? Fmt(L"process %u", source.pid).c_str() : L"output",
                             now.kind == CaptureState::Kind::Recording ? (program ? L"recording" : now.device.c_str()) : L"not recording",
                             now.silenced ? L", turned down by somebody who insists" : L"", static_cast<unsigned>(now.error)));
            told = now;
            Tell(now);
        }
        if (!stream.IsOpen()) {
            // A device that comes back is reported, and wakes us. A program that gives one back is not.
            WaitForSingleObject(wake, RetryDelay(failures));
            continue;
        }

        const HANDLE handles[] = {stream.Ready(), wake, process};
        const DWORD what = WaitForMultipleObjects(process ? 3 : 2, handles, FALSE, INFINITE);
        if (what == WAIT_OBJECT_0 + 2) {
            CloseHandle(process);
            process = nullptr;
            now.ended = true;
        }
        if (stop) break;
        if (const HRESULT hr = stream.Drain(*rings); FAILED(hr)) {
            // One that had been working is opened again at once; one that breaks each time, less and less often.
            if (Now() - opened > kSecond) failures = 0;
            ++failures;
            stream.Close();
            if (const DWORD delay = RetryDelay(failures)) WaitForSingleObject(wake, delay);
        }
    }
    if (process) CloseHandle(process);
}

// ---------------------------------------------------------------- on the UI thread

Capture::Capture(const CaptureSource& source, double seconds, std::function<void()> changed, const Capture* before)
    : engine_(Engine::For(source)), changed_(std::move(changed)) {
    auto ring = before ? std::make_shared<Ring>(seconds, *before->ring_) : std::make_shared<Ring>(seconds, Now());
    ring_ = ring;
    engine_->Add(this, std::move(ring));
}

Capture::~Capture() {
    engine_->Remove(this);
}

const CaptureState& Capture::State() const {
    return engine_->state;
}

bool WaitForCapturesToEnd(DWORD ms) {
    Threads& threads = AllThreads();
    std::unique_lock<std::mutex> hold(threads.lock);
    return threads.ended.wait_for(hold, std::chrono::milliseconds(ms), [&] { return threads.running == 0; });
}

}  // namespace mixbar::audio
