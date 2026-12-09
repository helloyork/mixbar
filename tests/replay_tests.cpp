// The replay buffer: its settings, what ends up in a file, and what it tells the user.
#include <windows.h>

#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "audio/wav.h"
#include "check.h"
#include "features/replay.h"

using namespace mixbar;
using audio::Frame;
using audio::kRate;
using audio::kSecond;
using Outcome = SavedReplay::Outcome;

namespace {

constexpr audio::Ticks kStart = 777'000'000'000;
constexpr SYSTEMTIME kTime = {2026, 12, 1, 7, 14, 3, 22, 0};

// Settings with this one in them.
struct With : Store {
    With(const wchar_t* key, json::Value value) { Section(L"replay").Set(key, std::move(value)); }
};

// Sound in which every frame is another: its number, in steps of a 24-bit sample.
Frame Numbered(int64_t i) {
    return {static_cast<float>(i % 8'000'000 + 1) / 8388608, -static_cast<float>(i % 8'000'000 + 1) / 8388608};
}

void Play(audio::Ring& ring, double from, double to) {
    std::vector<Frame> piece(kRate / 100);
    int64_t at = std::llround(from * kRate);
    for (; at < std::llround(to * kRate); at += static_cast<int64_t>(piece.size())) {
        for (size_t i = 0; i < piece.size(); ++i) piece[i] = Numbered(at + static_cast<int64_t>(i));
        ring.Append(kStart + at * kSecond / kRate, piece.data(), piece.size(), false);
    }
}

// Saves into a folder of its own, reads the file back as frame numbers (0 for silence) and deletes it.
struct Saving {
    SavedReplay saved;
    std::vector<int> frames;

    Saving(const audio::Ring& ring, double when, double seconds) {
        wchar_t temp[MAX_PATH], folder[MAX_PATH];
        GetTempPathW(MAX_PATH, temp);
        GetTempFileNameW(temp, L"mix", 0, folder);
        DeleteFileW(folder);
        saved = SaveReplay(ring, kStart + std::llround(when * kSecond), seconds, folder, L"回放", kTime);
        if (!saved.path.empty()) {
            std::ifstream in(saved.path.c_str(), std::ios::binary);
            const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), {});
            for (size_t i = audio::kWavHeaderBytes; i + 6 <= bytes.size(); i += 6) {
                const auto* b = reinterpret_cast<const uint8_t*>(&bytes[i]);
                frames.push_back(b[0] | b[1] << 8 | b[2] << 16);
            }
        }
        DeleteFileW(saved.path.c_str());
        RemoveDirectoryW(folder);
    }
    bool Follows(size_t from, size_t to) const {  // without a frame missing or twice
        for (size_t i = from + 1; i < to; ++i)
            if (frames[i] != frames[i - 1] + 1) return false;
        return true;
    }
};

}  // namespace

TEST(ReplayLengthComesFromTheSettingsWithinLimits) {
    CHECK(ReplaySeconds(Store()) == 30);
    CHECK(ReplaySeconds(With(L"seconds", 60)) == 60);
    CHECK(ReplaySeconds(With(L"seconds", 1)) == 5);
    CHECK(ReplaySeconds(With(L"seconds", 100000)) == 300);
    CHECK(ReplaySeconds(With(L"seconds", L"long")) == 30);
}

TEST(ReplayFolderIsInTheMusicFolderUnlessChosen) {
    const std::wstring music = L"C:\\Users\\me\\Music";
    CHECK(ReplayFolder(L"", music) == L"C:\\Users\\me\\Music\\Mixbar");
    CHECK(ReplayFolder(L"", L"").empty());
    CHECK(ReplayFolder(L"D:\\录音", music) == L"D:\\录音");
    CHECK(ReplayFolder(L"\\\\nas\\audio", L"") == L"\\\\nas\\audio");
    // Never relative to wherever Mixbar happens to have been started.
    CHECK(ReplayFolder(L"clips", music) == L"C:\\Users\\me\\Music\\clips");
    SetEnvironmentVariableW(L"MIXBAR_TEST_FOLDER", L"E:\\x");
    CHECK(ReplayFolder(L"%MIXBAR_TEST_FOLDER%\\y", music) == L"E:\\x\\y");
    SetEnvironmentVariableW(L"MIXBAR_TEST_FOLDER", nullptr);
}

TEST(ReplaySavesTheLastSecondsUpToNow) {
    audio::Ring ring(5, kStart);
    Play(ring, 0, 12);
    const Saving s(ring, 11.5, 5);  // what is stamped later than now has not been heard yet
    CHECK(s.saved.outcome == Outcome::Done);
    CHECK(s.saved.seconds == 5 && !s.saved.silent);
    CHECK(s.frames.size() == 5 * static_cast<size_t>(kRate));
    if (s.frames.size() != 5 * static_cast<size_t>(kRate)) return;
    CHECK(s.frames.front() == 6.5 * kRate + 1);
    CHECK(s.Follows(0, s.frames.size()));
}

TEST(ReplaySavesWhatThereIsWhenItHasJustBegun) {
    audio::Ring ring(30, kStart);
    Play(ring, 0, 2);
    const Saving s(ring, 2, 30);
    CHECK(s.saved.outcome == Outcome::Done && s.saved.seconds == 2);
    CHECK(s.frames.size() == 2 * static_cast<size_t>(kRate) && s.frames.front() == 1);
    const Saving at_once(ring, 0.01, 30);
    CHECK(at_once.saved.outcome == Outcome::Nothing && at_once.saved.path.empty());
}

TEST(ReplaySavesSilenceOfTheRightLength) {
    // 2 s of sound, 1 s without any, 1 s of sound, and then nothing for 1.5 s up to now.
    audio::Ring ring(5, kStart);
    Play(ring, 0, 2);
    Play(ring, 3, 4);
    const Saving s(ring, 5.5, 5);
    CHECK(s.saved.seconds == 5 && s.frames.size() == 5 * static_cast<size_t>(kRate));
    if (s.frames.size() != 5 * static_cast<size_t>(kRate)) return;
    const auto at = [](double seconds) { return static_cast<size_t>((seconds - 0.5) * kRate); };
    CHECK(s.frames[0] == kRate / 2 + 1 && s.Follows(0, at(2)));
    CHECK(s.frames[at(2)] == 0 && s.frames[at(3) - 1] == 0);
    CHECK(s.frames[at(3)] == 3 * kRate + 1 && s.Follows(at(3), at(4)));
    CHECK(s.frames[at(4)] == 0 && s.frames.back() == 0);
}

TEST(ReplayOfNothingSaysThatItIsSilent) {
    audio::Ring ring(5, kStart);
    const Saving s(ring, 20, 5);
    CHECK(s.saved.outcome == Outcome::Done && s.saved.silent && s.saved.seconds == 5);
    CHECK(ReplayNotice(s.saved).text == L"5 秒，无声");
}

TEST(ReplayThatCameTooLateSavesWhatIsLeft) {
    audio::Ring ring(5, kStart);
    Play(ring, 0, 13);
    const Saving s(ring, 9, 5);  // the pool was busy for 4 s; the ring holds 7
    CHECK(s.saved.outcome == Outcome::Done);
    CHECK(s.saved.seconds > 2.9 && s.saved.seconds < 3.1);
    CHECK(s.frames.size() == static_cast<size_t>(std::llround(s.saved.seconds * kRate)));
    CHECK(s.Follows(0, s.frames.size()) && s.frames.back() == 9 * kRate);
}

TEST(ReplaySectorOffersOnlyWhatThereIs) {
    Replay::State off;
    const wheel::Item none = ReplaySector(off);
    CHECK(none.label == L"回放缓冲" && none.detail == L"未开启" && !none.on);
    Replay::State waiting;
    waiting.waiting = true;
    CHECK(ReplaySector(waiting).label == none.label && ReplaySector(waiting).detail == L"等待播放");
    Replay::State on;
    on.running = true;
    on.seconds = on.held = 30;
    CHECK(ReplaySector(on).label == L"保存回放" && ReplaySector(on).detail == L"30 秒");
    on.held = 12.4;
    CHECK(ReplaySector(on).detail == L"12 秒");
    on.held = 0.2;
    CHECK(ReplaySector(on).detail == L"缓冲为空");
}

TEST(ReplayNoticesSayWhatHappened) {
    const auto is = [](const ui::Notice& n, const wchar_t* title, const wchar_t* text) { return n.title == title && n.text == text; };
    SavedReplay saved;
    CHECK(is(ReplayNotice(saved), L"回放缓冲未开启", L""));
    saved.outcome = Outcome::Nothing;
    CHECK(is(ReplayNotice(saved), L"回放缓冲为空", L""));
    saved.outcome = Outcome::Done;
    saved.seconds = 29.98;
    CHECK(is(ReplayNotice(saved), L"已保存回放", L"30 秒") && ReplayNotice(saved).tone == ui::Notice::Tone::Plain);
    saved.seconds = 80;
    CHECK(is(ReplayNotice(saved), L"已保存回放", L"1 分 20 秒"));
    saved.seconds = 0.4;
    CHECK(is(ReplayNotice(saved), L"已保存回放", L"不足 1 秒"));
    saved.outcome = Outcome::Failed;
    for (const auto& [error, reason] : std::vector<std::pair<DWORD, const wchar_t*>>{{ERROR_DISK_FULL, L"磁盘空间不足"},
                                                                                    {ERROR_ACCESS_DENIED, L"无法写入文件夹"},
                                                                                    {ERROR_PATH_NOT_FOUND, L"文件夹不存在"},
                                                                                    {ERROR_IO_DEVICE, L"写入错误 1117"}}) {
        saved.error = error;
        CHECK(is(ReplayNotice(saved), L"保存失败", reason) && ReplayNotice(saved).tone == ui::Notice::Tone::Quiet);
    }
}
