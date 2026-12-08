// A media player that plays nothing: it makes no sound and has no window, but Windows lists it among
// the players, with a piece, a cover and a position, and passes the media commands on to it. For
// checking src/media without touching the players of whoever owns the computer.
//
//   player --id Mixbar.Test.A --seconds 30 --log a.log [--title T] [--artist A] [--album B]
//          [--duration MS] [--position MS] [--paused] [--without next,previous,play,pause,seek,cover]
//          [--deaf]
//
// --id is the application user model id it is listed under. Next and previous go to pieces called
// "T (2)", "T (3)" and so on. --deaf stops answering anything once it is listed, as a hung program does.
// What happens goes to the log, a line each: "ready", "command play", "command seek 61000", "exit".
//
// While it runs as "playing", Windows may send the media keys of the keyboard to it: keep runs short.

#include <windows.h>
#include <share.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Playback.h>
#include <winrt/Windows.Storage.Streams.h>

#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "core/ui_thread.h"

namespace media = winrt::Windows::Media;
namespace streams = winrt::Windows::Storage::Streams;
using winrt::Windows::Foundation::TimeSpan;
using std::chrono::milliseconds;

namespace {

std::vector<std::wstring> g_args;
FILE* g_log = nullptr;

std::wstring Arg(const wchar_t* name, const wchar_t* fallback) {
    for (size_t i = 0; i + 1 < g_args.size(); ++i)
        if (g_args[i] == name) return g_args[i + 1];
    return fallback;
}

bool Flag(const wchar_t* name) {
    for (const std::wstring& a : g_args)
        if (a == name) return true;
    return false;
}

void Say(const std::string& line) {
    if (!g_log) return;
    std::fprintf(g_log, "%s\n", line.c_str());
    std::fflush(g_log);
}

// A plain 32 by 32 picture, as a BMP file: 3126 bytes that the check compares with what arrives.
std::vector<uint8_t> Picture() {
    constexpr int kSide = 32, kPixels = kSide * kSide * 3;
    std::vector<uint8_t> bytes(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + kPixels);
    BITMAPFILEHEADER file{};
    file.bfType = 0x4D42;
    file.bfSize = static_cast<DWORD>(bytes.size());
    file.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    BITMAPINFOHEADER info{sizeof(info), kSide, kSide, 1, 24, BI_RGB, kPixels};
    memcpy(bytes.data(), &file, sizeof(file));
    memcpy(bytes.data() + sizeof(file), &info, sizeof(info));
    for (int i = 0; i < kPixels; ++i) bytes[file.bfOffBits + i] = static_cast<uint8_t>(i * 7);
    return bytes;
}

class Player {
public:
    Player() {
        // The system's own player comes with transport controls that need no window. It is never given
        // anything to play, and told to leave the controls to us.
        player_.CommandManager().IsEnabled(false);
        controls_ = player_.SystemMediaTransportControls();
        title_ = Arg(L"--title", L"Test piece");
        position_ = milliseconds(_wtoi64(Arg(L"--position", L"0").c_str()));
        duration_ = milliseconds(_wtoi64(Arg(L"--duration", L"180000").c_str()));
        playing_ = !Flag(L"--paused");
        without_ = L"," + Arg(L"--without", L"") + L",";

        controls_.IsEnabled(true);
        controls_.IsPlayEnabled(Has(L"play"));
        controls_.IsPauseEnabled(Has(L"pause"));
        controls_.IsNextEnabled(Has(L"next"));
        controls_.IsPreviousEnabled(Has(L"previous"));
        // Both arrive on threads of the system's and are handled on ours, where everything else is.
        controls_.ButtonPressed([this](auto&&, const media::SystemMediaTransportControlsButtonPressedEventArgs& e) {
            mixbar::ui_thread::Post([this, button = e.Button()] { OnButton(button); });
        });
        if (Has(L"seek"))
            controls_.PlaybackPositionChangeRequested(
                [this](auto&&, const media::PlaybackPositionChangeRequestedEventArgs& e) {
                    const auto to = std::chrono::duration_cast<milliseconds>(e.RequestedPlaybackPosition());
                    mixbar::ui_thread::Post([this, to] {
                        Say("command seek " + std::to_string(to.count()));
                        position_ = to;
                        ShowState();
                    });
                });
        ShowPiece();
        ShowState();
    }

private:
    bool Has(const std::wstring& what) const { return without_.find(L"," + what + L",") == std::wstring::npos; }

    void ShowPiece() {
        const auto show = controls_.DisplayUpdater();
        show.Type(media::MediaPlaybackType::Music);
        const auto music = show.MusicProperties();
        music.Title(number_ == 1 ? title_ : title_ + L" (" + std::to_wstring(number_) + L")");
        music.Artist(Arg(L"--artist", L"Nobody"));
        music.AlbumTitle(Arg(L"--album", L"Silence"));
        if (Has(L"cover")) {
            const std::vector<uint8_t> bytes = Picture();
            const streams::Buffer buffer(static_cast<uint32_t>(bytes.size()));
            memcpy(buffer.data(), bytes.data(), bytes.size());
            buffer.Length(static_cast<uint32_t>(bytes.size()));
            const streams::InMemoryRandomAccessStream stream;
            stream.WriteAsync(buffer).Completed([stream, show](auto&&, auto&&) {
                stream.Seek(0);
                show.Thumbnail(streams::RandomAccessStreamReference::CreateFromStream(stream));
                show.Update();
            });
        } else {
            show.Update();
        }
    }

    void ShowState() {
        controls_.PlaybackStatus(playing_ ? media::MediaPlaybackStatus::Playing : media::MediaPlaybackStatus::Paused);
        media::SystemMediaTransportControlsTimelineProperties line;
        line.StartTime(TimeSpan(0));
        line.EndTime(duration_);
        line.Position(position_);
        line.MinSeekTime(TimeSpan(0));
        line.MaxSeekTime(duration_);
        controls_.UpdateTimelineProperties(line);
    }

    void OnButton(media::SystemMediaTransportControlsButton button) {
        using Button = media::SystemMediaTransportControlsButton;
        switch (button) {
        case Button::Play:
        case Button::Pause:
            playing_ = button == Button::Play;
            Say(playing_ ? "command play" : "command pause");
            break;
        case Button::Next:
        case Button::Previous:
            Say(button == Button::Next ? "command next" : "command previous");
            number_ += button == Button::Next ? 1 : -1;
            position_ = milliseconds(0);
            ShowPiece();
            break;
        default:
            Say("command " + std::to_string(static_cast<int>(button)));
        }
        ShowState();
    }

    media::Playback::MediaPlayer player_;
    media::SystemMediaTransportControls controls_{nullptr};
    std::wstring title_, without_;
    milliseconds position_{}, duration_{};
    int number_ = 1;
    bool playing_ = true;
};

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    g_args.assign(argv + 1, argv + argc);
    LocalFree(argv);
    g_log = _wfsopen(Arg(L"--log", L"NUL").c_str(), L"w", _SH_DENYNO);  // the check reads it while we write

    winrt::init_apartment(winrt::apartment_type::single_threaded);
    if (const std::wstring id = Arg(L"--id", L""); !id.empty()) SetCurrentProcessExplicitAppUserModelID(id.c_str());
    mixbar::ui_thread::Init();

    try {
        const Player player;
        Say("ready");
        const UINT ms = 1000 * static_cast<UINT>(_wtoi(Arg(L"--seconds", L"20").c_str()));
        if (Flag(L"--deaf")) {
            // Long enough to be listed properly, and then not another message.
            const ULONGLONG end = GetTickCount64() + 1500;
            while (GetTickCount64() < end) {
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, QS_ALLINPUT);
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
            }
            Say("deaf");
            Sleep(ms);
        } else {
            SetTimer(nullptr, 0, ms, [](HWND, UINT, UINT_PTR, DWORD) { PostQuitMessage(0); });
            MSG msg;
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
        }
    } catch (const winrt::hresult_error& e) {
        Say("failed " + winrt::to_string(e.message()));
        return 1;
    }
    Say("exit");
    return 0;
}
