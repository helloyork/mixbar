#include "check.h"
#include "core/json.h"
#include "overlay/background.h"

using namespace mixbar;
using overlay::Background;

namespace {

json::Value Read(const char* text) {
    return json::Parse(text).value_or(json::Value::Object());
}

}  // namespace

TEST(BackgroundIsReadFromTheSettings) {
    CHECK(overlay::ReadBackground(Read(R"({"overlay": {"background": "dim"}})")) == Background::Dim);
    CHECK(overlay::ReadBackground(Read(R"({"overlay": {"background": "blur"}})")) == Background::Blur);
}

TEST(BackgroundIsDimUnlessTheSettingsSayBlur) {
    CHECK(overlay::ReadBackground(Read("{}")) == Background::Dim);
    CHECK(overlay::ReadBackground(Read(R"({"overlay": {"hotkey": "none"}})")) == Background::Dim);
    CHECK(overlay::ReadBackground(Read(R"({"overlay": {"background": "frosted"}})")) == Background::Dim);  // a newer Mixbar's
    CHECK(overlay::ReadBackground(Read(R"({"overlay": {"background": "Blur"}})")) == Background::Dim);
    CHECK(overlay::ReadBackground(Read(R"({"overlay": {"background": 1}})")) == Background::Dim);
    CHECK(overlay::ReadBackground(Read(R"({"overlay": {"background": null}})")) == Background::Dim);
    CHECK(overlay::ReadBackground(Read(R"({"overlay": "blur"})")) == Background::Dim);
}

TEST(BackgroundIsWrittenNextToWhatIsThere) {
    json::Value settings = Read(R"({"overlay": {"hotkey": "win+shift+x"}})");
    overlay::WriteBackground(settings.At(L"overlay"), Background::Blur);
    CHECK(json::Dump(settings) == "{\n  \"overlay\": {\n    \"hotkey\": \"win+shift+x\",\n    \"background\": \"blur\"\n  }\n}\n");
    CHECK(overlay::ReadBackground(settings) == Background::Blur);
    overlay::WriteBackground(settings.At(L"overlay"), Background::Dim);
    CHECK(settings[L"overlay"][L"background"].AsString() == L"dim");
    CHECK(overlay::ReadBackground(settings) == Background::Dim);
}

TEST(BackgroundBlurIsLighterButOnlyWithTheBlur) {
    const overlay::BackgroundLook dim = overlay::LookOf(Background::Dim), blur = overlay::LookOf(Background::Blur);
    CHECK(!dim.blur && !dim.busiesGpu);
    CHECK(blur.blur && blur.busiesGpu);
    CHECK(blur.veil > 0 && blur.veil < dim.veil);
}

TEST(BackgroundOnlyTheBlurIsAskedAboutAndOnlyWithoutADiscreteGpu) {
    CHECK(overlay::AskBeforeChoosing(Background::Blur, false));
    CHECK(!overlay::AskBeforeChoosing(Background::Blur, true));
    CHECK(!overlay::AskBeforeChoosing(Background::Dim, false));
    CHECK(!overlay::AskBeforeChoosing(Background::Dim, true));
}

TEST(BackgroundChoiceTellsOfChangesOnly) {
    overlay::BackgroundChoice choice;
    int told = 0;
    choice.onChanged = [&] { ++told; };
    CHECK(choice.Get() == Background::Dim);
    choice.Set(Background::Dim);
    CHECK(told == 0);
    choice.Set(Background::Blur);
    CHECK(told == 1 && choice.Get() == Background::Blur);
    choice.Set(Background::Blur);
    CHECK(told == 1);
    choice.Set(Background::Dim);
    CHECK(told == 2);
}
