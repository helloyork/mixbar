// WAV files: the bytes of the header, the samples, the names, and never writing over anything.
#include <windows.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "audio/wav.h"
#include "check.h"

using namespace mixbar::audio;

namespace {

constexpr SYSTEMTIME kTime = {2026, 12, 1, 7, 14, 3, 22, 512};

int Sample(float v) {
    const Frame f{v, v};
    uint8_t b[kWavFrameBytes];
    ToPcm24(&f, 1, b);
    CHECK(std::memcmp(b, b + 3, 3) == 0);
    return static_cast<int>(static_cast<uint32_t>(b[0]) << 8 | static_cast<uint32_t>(b[1]) << 16 | static_cast<uint32_t>(b[2]) << 24) >> 8;
}

// A folder of the test's own that is gone afterwards.
struct Folder {
    std::wstring path;
    Folder() {
        wchar_t temp[MAX_PATH], name[MAX_PATH];
        GetTempPathW(MAX_PATH, temp);
        GetTempFileNameW(temp, L"mix", 0, name);
        DeleteFileW(name);
        path = name;
    }
    ~Folder() {
        for (const std::wstring& f : Files()) DeleteFileW((path + L"\\" + f).c_str());
        RemoveDirectoryW(path.c_str());
    }
    std::vector<std::wstring> Files() const {
        std::vector<std::wstring> files;
        WIN32_FIND_DATAW d;
        const HANDLE h = FindFirstFileW((path + L"\\*").c_str(), &d);
        if (h == INVALID_HANDLE_VALUE) return files;
        do {
            if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) files.push_back(d.cFileName);
        } while (FindNextFileW(h, &d));
        FindClose(h);
        return files;
    }
};

std::vector<uint8_t> Contents(const std::wstring& path) {
    std::vector<uint8_t> bytes;
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return bytes;
    bytes.resize(GetFileSize(h, nullptr));
    DWORD n = 0;
    if (!ReadFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &n, nullptr)) bytes.clear();
    CloseHandle(h);
    return bytes;
}

}  // namespace

TEST(WavHeaderIsWhatTheSpecificationSays) {
    // One second: 48000 frames of 6 bytes are 288000 = 0x00046500 bytes.
    const uint8_t expected[kWavHeaderBytes] = {
        'R', 'I', 'F', 'F', 0x48, 0x65, 0x04, 0x00,  // everything after these 8 bytes: 72 + 288000
        'W', 'A', 'V', 'E',
        'f', 'm', 't', ' ', 40, 0, 0, 0,
        0xFE, 0xFF,              // WAVE_FORMAT_EXTENSIBLE
        2, 0,                    // channels
        0x80, 0xBB, 0x00, 0x00,  // 48000 frames a second
        0x00, 0x65, 0x04, 0x00,  // 288000 bytes a second
        6, 0,                    // bytes a frame
        24, 0,                   // bits a sample
        22, 0,                   // bytes to follow
        24, 0,                   // of which valid
        3, 0, 0, 0,              // front left and front right
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71,  // PCM
        'f', 'a', 'c', 't', 4, 0, 0, 0,
        0x80, 0xBB, 0x00, 0x00,  // frames
        'd', 'a', 't', 'a', 0x00, 0x65, 0x04, 0x00,
    };
    const auto header = WavHeader(48000);
    CHECK(std::memcmp(header.data(), expected, sizeof(expected)) == 0);
}

TEST(WavSamplesAreRoundedAndClipped) {
    CHECK(Sample(0) == 0);
    CHECK(Sample(0.5f) == 4194304);
    CHECK(Sample(-0.5f) == -4194304);
    CHECK(Sample(-1) == -8388608);
    CHECK(Sample(1) == 8388607);
    CHECK(Sample(1.7f) == 8388607);
    CHECK(Sample(-1.7f) == -8388608);
    CHECK(Sample(1.0f / 8388608) == 1);
    CHECK(Sample(-1.0f / 8388608) == -1);
    CHECK(Sample(0.4f / 8388608) == 0);
    CHECK(Sample(0.6f / 8388608) == 1);
    CHECK(Sample(std::numeric_limits<float>::infinity()) == 8388607);
    CHECK(Sample(std::numeric_limits<float>::quiet_NaN()) == 0);
}

TEST(WavKeepsLeftAndRightApart) {
    const Frame in[2] = {{0.25f, -0.25f}, {1.0f / 8388608, 2.0f / 8388608}};
    uint8_t out[2 * kWavFrameBytes];
    ToPcm24(in, 2, out);
    const uint8_t expected[] = {0x00, 0x00, 0x20, 0x00, 0x00, 0xE0, 0x01, 0x00, 0x00, 0x02, 0x00, 0x00};
    CHECK(std::memcmp(out, expected, sizeof(expected)) == 0);
}

TEST(RecordingsAreNamedByDateAndTime) {
    CHECK(RecordingName(L"回放", kTime, 1) == L"回放 2026-12-07 14-03-22.wav");
    CHECK(RecordingName(L"回放", kTime, 2) == L"回放 2026-12-07 14-03-22 (2).wav");
    CHECK(RecordingName(L"", kTime, 1) == L"2026-12-07 14-03-22.wav");
    // A program may be called anything.
    CHECK(RecordingName(L"回放 AC/DC: \"Live\" <1>|?*\\\t", kTime, 1) == L"回放 ACDC Live 1 2026-12-07 14-03-22.wav");
    CHECK(RecordingName(std::wstring(500, L'x'), kTime, 1).size() < 120);
}

TEST(WavFilesHoldTheirSound) {
    const Folder folder;
    const std::vector<uint8_t> pcm = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    const WavFile file = WriteWav(folder.path, L"回放", kTime, pcm);  // also makes the folder
    CHECK(file.error == ERROR_SUCCESS);
    CHECK(file.path == folder.path + L"\\回放 2026-12-07 14-03-22.wav");
    const std::vector<uint8_t> bytes = Contents(file.path);
    const auto header = WavHeader(2);
    CHECK(bytes.size() == header.size() + pcm.size());
    if (bytes.size() != header.size() + pcm.size()) return;
    CHECK(std::memcmp(bytes.data(), header.data(), header.size()) == 0);
    CHECK(std::memcmp(bytes.data() + header.size(), pcm.data(), pcm.size()) == 0);
}

TEST(WavFilesNeverReplaceOthers) {
    const Folder folder;
    std::vector<std::wstring> paths;
    for (uint8_t i = 1; i <= 10; ++i) paths.push_back(WriteWav(folder.path, L"回放", kTime, std::vector<uint8_t>(6, i)).path);
    CHECK(folder.Files().size() == 10);
    CHECK(paths[9].ends_with(L" (10).wav"));
    for (uint8_t i = 1; i <= 10; ++i) {
        const std::vector<uint8_t> bytes = Contents(paths[i - 1]);
        CHECK(bytes.size() == kWavHeaderBytes + 6 && bytes.back() == i);
    }
}

TEST(WavSaysWhyItCouldNotWrite) {
    // A file where the folder should be.
    const Folder folder;
    const std::wstring file = WriteWav(folder.path, L"x", kTime, std::vector<uint8_t>(6)).path;
    const WavFile inside = WriteWav(file, L"x", kTime, std::vector<uint8_t>(6));
    CHECK(inside.path.empty() && inside.error != ERROR_SUCCESS);
    const WavFile impossible = WriteWav(folder.path + L"\\a|b", L"x", kTime, std::vector<uint8_t>(6));
    CHECK(impossible.path.empty() && impossible.error != ERROR_SUCCESS);
    CHECK(folder.Files().size() == 1);
}