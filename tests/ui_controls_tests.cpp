#include <objbase.h>

#include "check.h"
#include "ui/controls.h"
#include "ui/picture.h"
#include "ui_stage.h"

using namespace mixbar::ui;

// ---- sliders

TEST(UiSliderFollowsThePointerExactlyAtEveryScale) {
    for (const float scale : {1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.5f, 3.0f}) {
        Stage s(scale, {600, 100});
        Layer& layer = s.Add({30, 10, 400, 40});
        auto& slider = layer.SetRoot<Slider>(0.5f);
        s.scene.Layout();
        const float left = slider.WindowBounds().x;
        float reported = -1;
        slider.onChange = [&](float v) { reported = v; };

        // Taken by the cap, two pixels beside its middle: it stays two pixels beside the pointer, all the way.
        const float middle = std::round((left + slider.Track().CapCenter(0.5f)) * scale);
        const float grab = middle + 2;
        s.scene.PointerDown({grab / scale, 30});
        CHECK(Near(slider.Value(), 0.5f, 0.0001f));  // touching it does not move it
        const float off = grab / scale - left - slider.Track().CapCenter(0.5f);
        float last = -1;
        int same = 0;
        for (int px = static_cast<int>(30 * scale); px <= static_cast<int>(430 * scale); ++px) {
            const float x = px / scale;
            s.scene.PointerMove({x, 500});  // how far above or below does not matter
            const float cap = left + slider.Track().CapCenter(slider.Value());
            const bool inside = slider.Value() > 0 && slider.Value() < 1;
            if (inside) CHECK(Near((cap + off) * scale, static_cast<float>(px), 0.02f));
            if (inside && slider.Value() <= last) ++same;
            last = slider.Value();
        }
        CHECK(same == 0);  // every pixel is another value
        s.scene.PointerMove({-100, 30});
        CHECK(slider.Value() == 0 && reported == 0);
        s.scene.PointerMove({5000, 30});
        CHECK(slider.Value() == 1 && reported == 1);
        s.scene.PointerUp({5000, 30});
        CHECK(slider.Value() == 1);
    }
}

TEST(UiSliderTrackTurnsValuesIntoPlacesAndBack) {
    for (const float width : {60.0f, 123.4f, 1000.0f}) {
        const SliderTrack t{7, width, 6};
        CHECK(Near(t.CapCenter(0), 10) && Near(t.CapCenter(1), 7 + width - 3));
        for (int i = 0; i <= 100; ++i) CHECK(Near(t.ValueAt(t.CapCenter(i / 100.0f)), i / 100.0f, 0.0001f));
        CHECK(t.ValueAt(-50) == 0 && t.ValueAt(5000) == 1);
    }
    // Narrower than its cap: nothing to choose, and nothing to divide by.
    const SliderTrack none{0, 4, 6};
    CHECK(none.ValueAt(2) == 0);
}

TEST(UiSliderComesToAPressBesideTheCap) {
    Stage s;
    auto& slider = s.Add({0, 0, 206, 30}).SetRoot<Slider>(0.1f);
    std::vector<float> changes, commits;
    slider.onChange = [&](float v) { changes.push_back(v); };
    slider.onCommit = [&](float v) { commits.push_back(v); };
    s.scene.PointerDown({153, 15});
    CHECK(Near(slider.Value(), 0.75f));  // with its middle, at once
    s.scene.PointerMove({163, 15});
    CHECK(Near(slider.Value(), 0.80f));
    CHECK(commits.empty());
    s.scene.PointerUp({163, 15});
    CHECK(changes.size() == 2 && commits.size() == 1 && Near(commits[0], 0.80f));
}

TEST(UiSliderInTheHandIsNotMovedFromElsewhere) {
    Stage s;
    auto& slider = s.Add({0, 0, 206, 30}).SetRoot<Slider>(0.5f);
    int changes = 0;
    slider.onChange = [&](float) { ++changes; };
    slider.SetValue(0.6f);
    CHECK(slider.Value() == 0.6f && changes == 0);  // a setter does not call back
    s.scene.PointerDown({103, 15});
    s.scene.PointerMove({143, 15});
    const float mine = slider.Value();
    slider.SetValue(0.2f);  // what the system reports from a moment ago
    CHECK(slider.Value() == mine);
    s.scene.PointerUp({143, 15});
    slider.SetValue(0.2f);
    CHECK(slider.Value() == 0.2f);
    slider.SetValue(7);
    CHECK(slider.Value() == 1);
    slider.SetValue(std::nanf(""));
    CHECK(slider.Value() == 1);
}

TEST(UiSliderTurnsByOnePercent) {
    float rest = 0;
    CHECK(Near(StepByPercent(0.41f, 1, &rest), 0.42f));
    CHECK(Near(StepByPercent(0.416f, 1, &rest), 0.43f));  // lands on whole percents
    CHECK(Near(StepByPercent(0.416f, -1, &rest), 0.41f));
    CHECK(Near(StepByPercent(0.5f, -3, &rest), 0.47f));
    CHECK(StepByPercent(0.99f, 5, &rest) == 1 && StepByPercent(0.01f, -5, &rest) == 0);
    // A touchpad's parts of a notch add up, however they are rounded.
    float v = 0.5f;
    for (int i = 0; i < 100; ++i) v = StepByPercent(v, 0.1f, &rest);
    CHECK(Near(v, 0.60f));
    // Turning round starts anew.
    rest = 0;
    v = StepByPercent(0.5f, 0.9f, &rest);
    v = StepByPercent(v, -0.9f, &rest);
    CHECK(v == 0.5f);
    v = StepByPercent(v, -0.2f, &rest);
    CHECK(Near(v, 0.49f));

    Stage s;
    auto& slider = s.Add({0, 0, 206, 30}).SetRoot<Slider>(0.5f);
    int changes = 0, commits = 0;
    slider.onChange = [&](float) { ++changes; };
    slider.onCommit = [&](float) { ++commits; };
    s.scene.PointerWheel({20, 15}, 1);
    CHECK(Near(slider.Value(), 0.51f) && changes == 1 && commits == 1);
    s.scene.PointerDown({105, 15});
    s.scene.PointerWheel({105, 15}, 1);  // not while it is in the hand
    CHECK(Near(slider.Value(), 0.51f));
}

TEST(UiLevelOnlyDrawsItsStrip) {
    Stage s;
    Layer& layer = s.Add({0, 0, 206, 60});
    auto& slider = layer.SetRoot<LevelSlider>(0.5f);
    s.Drawn();
    slider.SetLevel(0.5f);
    s.time += 0.005;
    s.scene.Frame();
    CHECK(layer.Dirty().Rects().size() == 1 && layer.Dirty().Rects()[0].h <= 8);
    s.Run(1);
    CHECK(s.Still());  // the same peak for a second costs nothing
    s.Drawn();
    slider.SetLevel(0);
    CHECK(s.Run(3) > 20);  // it falls slowly, and then stops
    CHECK(s.Still());
    CHECK(MeterLength(0) == 0 && MeterLength(1) == 1 && Near(MeterLength(0.25f), 0.5f) && MeterLength(3) == 1);
}

// ---- the others

TEST(UiToggleTellsWhatTheUserDidOnly) {
    Stage s;
    auto& t = s.Add({0, 0, 40, 22}).SetRoot<Toggle>();
    std::vector<bool> told;
    t.onChange = [&](bool on) { told.push_back(on); };
    t.SetOn(true);
    CHECK(t.On() && told.empty());
    s.Click({10, 10});
    s.Click({10, 10});
    CHECK((told == std::vector<bool>{false, true}));
}

TEST(UiSegmentedChoosesOnThePress) {
    Stage s;
    auto& c = s.Add({0, 0, 304, 32}).SetRoot<Segmented>(std::vector<Choice>{{L"波形"}, {L"频谱"}, {L"电平"}}, 0);
    std::vector<int> told;
    c.onSelect = [&](int i) { told.push_back(i); };
    s.scene.PointerDown({250, 16});
    CHECK(c.Selected() == 2);
    s.scene.PointerUp({250, 16});
    s.Click({150, 16});
    s.Click({150, 16});  // it is that one already
    s.Click({0, 0});     // the rim belongs to the first
    CHECK((told == std::vector<int>{2, 1, 0}));
    c.SetSelected(1);
    CHECK(told.size() == 3);
}

namespace {

std::vector<Choice> Many(int n) {
    std::vector<Choice> c;
    for (int i = 0; i < n; ++i) c.push_back({L"输出设备 " + std::to_wstring(i + 1), 0xE7F5});
    return c;
}

}  // namespace

TEST(UiDropDownByTwoClicks) {
    Stage s;
    auto& d = s.Add({20, 20, 200, 32}).SetRoot<DropDown>(Many(4), 1);
    std::vector<int> told;
    d.onSelect = [&](int i) { told.push_back(i); };
    s.Click({100, 36});
    CHECK(d.IsOpen() && s.scene.Popup());
    const Rect list = s.scene.Popup()->Bounds();
    CHECK(list.y >= 52 && list.w >= 200 && list.Bottom() <= 300);
    s.Click({list.Center().x, list.Bottom() - 20});  // the last
    CHECK(!d.IsOpen() && d.Selected() == 3 && told == std::vector<int>{3});
    s.Run(1);
    CHECK(s.scene.Layers().size() == 1 && s.Still());

    // A second press on it closes the list again.
    s.Click({100, 36});
    s.Click({100, 36});
    CHECK(!d.IsOpen() && told.size() == 1);
}

TEST(UiDropDownInOneMovement) {
    Stage s;
    auto& d = s.Add({20, 20, 200, 32}).SetRoot<DropDown>(Many(4), 1);
    int told = -1;
    d.onSelect = [&](int i) { told = i; };
    s.scene.PointerDown({100, 36});
    const Rect list = s.scene.Popup()->Bounds();
    s.scene.PointerMove({list.Center().x, list.y + 20});
    s.scene.PointerUp({list.Center().x, list.y + 20});  // the first
    CHECK(told == 0 && !d.IsOpen());
}

TEST(UiDropDownWithMoreThanThereIsRoomFor) {
    Stage s;
    auto& d = s.Add({20, 20, 200, 32}).SetRoot<DropDown>(Many(60), 40);
    s.Click({100, 36});
    const Rect list = s.scene.Popup()->Bounds();
    CHECK(list.Bottom() <= 300);
    // It opens where the chosen one is.
    s.Click({list.Center().x, list.Bottom() - 20});
    CHECK(d.Selected() == 40);
}

TEST(UiDropDownMayGoWithItsListOpen) {
    for (int how = 0; how < 4; ++how) {
        Stage s;
        Layer& layer = s.Add({20, 20, 200, 60});
        auto& column = layer.SetRoot<Column>();
        auto& d = column.Add<DropDown>(Many(4), 1);
        if (how == 0) d.onSelect = [&](int) { column.Remove(d); };
        if (how == 1) d.onSelect = [&](int) { s.scene.RemoveLayer(layer); };
        s.Click({100, 36});
        const Rect list = s.scene.Popup()->Bounds();
        if (how == 2) column.Remove(d);
        if (how == 3) d.SetEnabled(false);
        if (how >= 2) CHECK(!s.scene.Popup());
        s.Click({list.Center().x, list.y + 20});
        s.Run(1);
        CHECK(!s.scene.Popup() && s.Still());
        CHECK(s.scene.Layers().size() == (how == 1 ? 0u : 1u));
    }
}

TEST(UiSliderTakesTheWheelOfWhatIsRoundIt) {
    Stage s;
    auto& slider = s.Add({0, 0, 206, 30}).SetRoot<Slider>(0.5f);
    std::vector<float> changes, commits;
    slider.onChange = [&](float v) { changes.push_back(v); };
    slider.onCommit = [&](float v) { commits.push_back(v); };
    slider.Turn(1);
    slider.Turn(0.5f);
    slider.Turn(0.5f);
    CHECK(Near(slider.Value(), 0.52f) && changes.size() == 2 && commits == changes);
    slider.SetValue(1);
    slider.Turn(1);
    CHECK(changes.size() == 2);  // nowhere to go
}

// ---- text of other programs

TEST(UiLabelStopsAfterSoManyLines) {
    Label one(L"短", TextStyle::Title);
    one.SetWrap(true, 2);
    const float line = LineHeight(TextStyle::Title);
    CHECK(Near(one.Measure({200, kUnbounded}).h, line));
    std::wstring words;
    for (int i = 0; i < 40; ++i) words += L"很长的曲名 and more ";
    Label many(words, TextStyle::Title);
    many.SetWrap(true, 2);
    CHECK(Near(many.Measure({200, kUnbounded}).h, 2 * line) && many.Measure({200, kUnbounded}).w <= 200);
    // Line breaks in a title do not take lines.
    Label broken(L"a\r\nb\nc", TextStyle::Title);
    broken.SetWrap(true, 2);
    CHECK(Near(broken.Measure({200, kUnbounded}).h, line));
}

// ---- pictures that have to be decoded

namespace {

// A bitmap file: red on the left, green in the middle, blue on the right.
std::vector<uint8_t> Bmp(int w, int h) {
    std::vector<uint8_t> f(54 + w * h * 4);
    const auto put = [&](size_t at, uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) f[at + i] = static_cast<uint8_t>(v >> (8 * i));
    };
    f[0] = 'B', f[1] = 'M';
    put(2, static_cast<uint32_t>(f.size()), 4), put(10, 54, 4), put(14, 40, 4);
    put(18, w, 4), put(22, h, 4), put(26, 1, 2), put(28, 32, 2), put(34, w * h * 4, 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) put(54 + (y * w + x) * 4, x < w / 3 ? 0xFF0000 : x < 2 * w / 3 ? 0x00FF00 : 0x0000FF, 4);
    return f;
}

}  // namespace

TEST(UiArtworkIsTheMiddleOfThePicture) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto wide = Artwork::Decode(Bmp(300, 100), 50);
    CHECK(wide && wide->width == 50 && wide->height == 50);
    if (wide) CHECK(wide->data[25 * 50 + 2] == 0xFF00FF00 && wide->data[25 * 50 + 47] == 0xFF00FF00);
    // Never made larger here, and a strip of one pixel is a picture too.
    const auto tiny = Artwork::Decode(Bmp(30, 12), 200);
    CHECK(tiny && tiny->width == 12);
    CHECK(Artwork::Decode(Bmp(900, 1), 64));
    // Not a picture, half a picture, nothing.
    CHECK(!Artwork::Decode({1, 2, 3, 4}, 64) && !Artwork::Decode({}, 64) && !Artwork::Decode(Bmp(30, 30), 0));
    if (SUCCEEDED(com)) CoUninitialize();
}
