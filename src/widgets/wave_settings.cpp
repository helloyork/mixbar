#include "widgets/wave_settings.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace mixbar::widgets {

namespace {

constexpr std::pair<WaveStyle, const wchar_t*> kStyles[] = {
    {WaveStyle::Line, L"line"}, {WaveStyle::Filled, L"filled"}, {WaveStyle::Bars, L"bars"}};

float Between(const json::Value& v, float fallback, float least, float most) {
    return std::clamp(static_cast<float>(v.AsNumber(fallback)), least, most);
}

// 0.4 and not 0.4000000059604645.
double Rounded(float v) { return std::round(v * 1000.0) / 1000.0; }

}  // namespace

WaveSettings LoadWave(const json::Value& settings) {
    WaveSettings w;
    w.program = settings[L"program"].AsString();
    if (!w.program.empty()) w.programName = settings[L"programName"].AsString();
    const std::wstring style = settings[L"style"].AsString();
    for (const auto& [value, name] : kStyles)
        if (style == name) w.style = value;
    w.accent = settings[L"colour"].AsString() != L"white";
    w.lineWidth = Between(settings[L"lineWidth"], w.lineWidth, WaveSettings::kLeastLine, WaveSettings::kMostLine);
    w.smoothing = Between(settings[L"smoothing"], w.smoothing, 0, 1);
    w.mirrored = settings[L"mirrored"].AsBool(w.mirrored);
    w.fade = settings[L"fade"].AsBool(w.fade);
    return w;
}

json::Value SaveWave(const WaveSettings& wave, json::Value settings) {
    settings.Set(L"program", wave.program);
    settings.Set(L"programName", wave.programName);
    for (const auto& [value, name] : kStyles)
        if (wave.style == value) settings.Set(L"style", name);
    settings.Set(L"colour", wave.accent ? L"accent" : L"white");
    settings.Set(L"lineWidth", Rounded(wave.lineWidth));
    settings.Set(L"smoothing", Rounded(wave.smoothing));
    settings.Set(L"mirrored", wave.mirrored);
    settings.Set(L"fade", wave.fade);
    return settings;
}

}  // namespace mixbar::widgets
