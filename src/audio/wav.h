// Recordings as files: WAV, 24 bits, two channels, at kRate.
//
// 24 bits because a recording can be quiet (the volume of a program is in it, see capture.h) and still has
// to be worth turning up; everything that plays or edits WAV files reads them.
#pragma once

#include <windows.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "audio/ring.h"

namespace mixbar::audio {

constexpr size_t kWavFrameBytes = 6;
constexpr size_t kWavHeaderBytes = 80;

// Everything in the file that comes before the sound.
std::array<uint8_t, kWavHeaderBytes> WavHeader(uint32_t frames);

// Rounded to the nearest step. What is beyond full scale is clipped, and what is not a number is silence.
// `out` has room for kWavFrameBytes a frame.
void ToPcm24(const Frame* in, size_t count, uint8_t* out);

// "Replay 2026-12-07 14-03-22.wav", with " (2)" and so on before the dot from the second attempt. What
// `what` contains that a file name cannot is left out.
std::wstring RecordingName(const std::wstring& what, const SYSTEMTIME& at, int attempt);

struct WavFile {
    std::wstring path;  // empty if it was not written
    DWORD error = ERROR_SUCCESS;
};

// Writes the sound (from ToPcm24) to a new file in the folder, under RecordingName. Creates the folder if it
// is not there. Never touches a file that is, and leaves none behind that is not complete.
WavFile WriteWav(const std::wstring& folder, const std::wstring& what, const SYSTEMTIME& at, const std::vector<uint8_t>& pcm);

}  // namespace mixbar::audio
