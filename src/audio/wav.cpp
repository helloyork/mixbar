#include "audio/wav.h"

#include <mmreg.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwchar>

#include "core/log.h"

namespace mixbar::audio {

namespace {

constexpr uint32_t kChannels = 2, kBits = 24;
constexpr uint32_t kFrontLeft = 1, kFrontRight = 2;  // SPEAKER_FRONT_LEFT, SPEAKER_FRONT_RIGHT
constexpr int kAttempts = 1000;

struct Writer {
    uint8_t* at;
    void Tag(const char* four) {
        std::memcpy(at, four, 4);
        at += 4;
    }
    void U16(uint32_t v) {
        *at++ = static_cast<uint8_t>(v);
        *at++ = static_cast<uint8_t>(v >> 8);
    }
    void U32(uint32_t v) {
        U16(v & 0xFFFF);
        U16(v >> 16);
    }
};

uint8_t* PutSample(float v, uint8_t* out) {
    const float scaled = std::isnan(v) ? 0.0f : std::clamp(v, -1.0f, 1.0f) * 8388608.0f;
    const long s = std::min(std::lrint(scaled), 8388607L);
    *out++ = static_cast<uint8_t>(s);
    *out++ = static_cast<uint8_t>(s >> 8);
    *out++ = static_cast<uint8_t>(s >> 16);
    return out;
}

}  // namespace

std::array<uint8_t, kWavHeaderBytes> WavHeader(uint32_t frames) {
    std::array<uint8_t, kWavHeaderBytes> header;
    const uint32_t data = frames * static_cast<uint32_t>(kWavFrameBytes);
    Writer w{header.data()};
    w.Tag("RIFF");
    w.U32(static_cast<uint32_t>(kWavHeaderBytes) - 8 + data);
    w.Tag("WAVE");

    // More than 16 bits are described by WAVEFORMATEXTENSIBLE, not by the plain format for PCM.
    w.Tag("fmt ");
    w.U32(40);
    w.U16(WAVE_FORMAT_EXTENSIBLE);
    w.U16(kChannels);
    w.U32(kRate);
    w.U32(kRate * static_cast<uint32_t>(kWavFrameBytes));
    w.U16(static_cast<uint32_t>(kWavFrameBytes));
    w.U16(kBits);
    w.U16(22);     // what follows of this chunk
    w.U16(kBits);  // all of them valid
    w.U32(kFrontLeft | kFrontRight);
    // KSDATAFORMAT_SUBTYPE_PCM, the way a GUID lies in a file.
    w.U32(WAVE_FORMAT_PCM);
    w.U16(0x0000);
    w.U16(0x0010);
    for (const int b : {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}) *w.at++ = static_cast<uint8_t>(b);

    w.Tag("fact");  // goes with every format but plain PCM
    w.U32(4);
    w.U32(frames);

    w.Tag("data");
    w.U32(data);
    return header;
}

void ToPcm24(const Frame* in, size_t count, uint8_t* out) {
    for (; count; --count, ++in) out = PutSample(in->right, PutSample(in->left, out));
}

std::wstring RecordingName(const std::wstring& what, const SYSTEMTIME& at, int attempt) {
    std::wstring name;
    for (const wchar_t c : what)
        if (c >= 32 && !std::wcschr(L"<>:\"/\\|?*", c) && name.size() < 80) name += c;
    while (!name.empty() && name.back() == L' ') name.pop_back();
    if (!name.empty()) name += L' ';
    name += Fmt(L"%04u-%02u-%02u %02u-%02u-%02u", at.wYear, at.wMonth, at.wDay, at.wHour, at.wMinute, at.wSecond);
    if (attempt > 1) name += Fmt(L" (%d)", attempt);
    return name + L".wav";
}

WavFile WriteWav(const std::wstring& folder, const std::wstring& what, const SYSTEMTIME& at, const std::vector<uint8_t>& pcm) {
    const int made = SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
    if (made != ERROR_SUCCESS && made != ERROR_ALREADY_EXISTS && made != ERROR_FILE_EXISTS) return {{}, static_cast<DWORD>(made)};

    HANDLE file = INVALID_HANDLE_VALUE;
    std::wstring path;
    for (int attempt = 1; attempt <= kAttempts && file == INVALID_HANDLE_VALUE; ++attempt) {
        path = folder + (folder.ends_with(L'\\') ? L"" : L"\\") + RecordingName(what, at, attempt);
        // DELETE, so that a file that could not be completed can be removed through this handle.
        file = CreateFileW(path.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) break;
        if (const DWORD error = GetLastError(); error != ERROR_FILE_EXISTS) return {{}, error};
    }
    if (file == INVALID_HANDLE_VALUE) return {{}, ERROR_FILE_EXISTS};

    const auto header = WavHeader(static_cast<uint32_t>(pcm.size() / kWavFrameBytes));
    const DWORD size = static_cast<DWORD>(pcm.size());
    DWORD written = 0, error = ERROR_SUCCESS;
    if (!WriteFile(file, header.data(), static_cast<DWORD>(header.size()), &written, nullptr) ||
        !WriteFile(file, pcm.data(), size, &written, nullptr))
        error = GetLastError();
    else if (written != size) error = ERROR_DISK_FULL;
    if (error != ERROR_SUCCESS) {
        FILE_DISPOSITION_INFO remove{TRUE};
        SetFileInformationByHandle(file, FileDispositionInfo, &remove, sizeof(remove));
        path.clear();
    }
    CloseHandle(file);
    return {path, error};
}

}  // namespace mixbar::audio
