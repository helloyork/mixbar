#include <objbase.h>

#include "check.h"
#include "ui/controls.h"
#include "ui/picture.h"
#include "ui_stage.h"

using namespace mixbar::ui;

// ---- sliders

namespace {

// Every slider does the same, whichever way it stands: these say where a place along it is. `along` counts from the end
// where it is at nothing.
struct Lying {
    using Control = LevelSlider;
    static constexpr float kCap = 6;
    static Rect Place(float length) { return {30, 10, length, 40}; }
    static Point At(const Rect& r, float along, float aside = 0) { return {r.x + along, r.Center().y + aside}; }
};
struct Standing {
    using Control = Fader;
    static constexpr float kCap = 12;
    static Rect Place(float length) { return {30, 10, 40, length}; }
    static Point At(const Rect& r, float along, float aside = 0) { return {r.Center().x + aside, r.Bottom() - along}; }
};

template <class How>
void FollowsThePointerExactly() {
    for (const float scale : {1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.5f, 3.0f}) {
        Stage s(scale, {600, 600});
        auto& slider = s.Add(How::Place(400)).template SetRoot<typename How::Control>(0.5f);
        s.scene.Layout();
        const Rect r = slider.WindowBounds();
        float reported = -1;
        slider.onChange = [&](float v) { reported = v; };

        // Taken by the cap, two pixels beside its middle: it stays two pixels beside the pointer, all the way.
        const float middle = std::round(slider.Track().CapCenter(0.5f) * scale);
        const float grab = (middle + 2) / scale, off = grab - slider.Track().CapCenter(0.5f);
        s.scene.PointerDown(How::At(r, grab));
        CHECK(Near(slider.Value(), 0.5f, 0.0001f));  // touching it does not move it
        float last = -1;
        int same = 0;
        for (int px = 0; px <= static_cast<int>(400 * scale); ++px) {
            const float at = px / scale;
            s.scene.PointerMove(How::At(r, at, 400));  // how far beside it does not matter
            const bool inside = slider.Value() > 0 && slider.Value() < 1;
            if (inside) CHECK(Near((slider.Track().CapCenter(slider.Value()) + off) * scale, static_cast<float>(px), 0.02f));
            if (inside && slider.Value() <= last) ++same;
            last = slider.Value();
            // The cap is where the track says.
            const Point cap = slider.CapAt(slider.Value()) + r.Origin(), same_ = How::At(r, slider.Track().CapCenter(slider.Value()));
            CHECK(Near(cap.x, same_.x) && Near(cap.y, same_.y));
        }
        CHECK(same == 0);  // every pixel is another value
        s.scene.PointerMove(How::At(r, -100));
        CHECK(slider.Value() == 0 && reported == 0);
        s.scene.PointerMove(How::At(r, 5000));
        CHECK(slider.Value() == 1 && reported == 1);
        s.scene.PointerUp(How::At(r, 5000));
        CHECK(slider.Value() == 1);
    }
}

template <class How>
void ComesToAPressBesideTheCap() {
    Stage s;
    auto& slider = s.Add(How::Place(200 + How::kCap)).template SetRoot<typename How::Control>(0.1f);
    s.scene.Layout();
    const Rect r = slider.WindowBounds();
    const float first = How::kCap / 2;
    std::vector<float> changes, commits;
    slider.onChange = [&](float v) { changes.push_back(v); };
    slider.onCommit = [&](float v) { commits.push_back(v); };
    s.scene.PointerDown(How::At(r, first + 150));
    CHECK(Near(slider.Value(), 0.75f));  // with its middle, at once
    s.scene.PointerMove(How::At(r, first + 160));
    CHECK(Near(slider.Value(), 0.80f));
    CHECK(commits.empty());
    s.scene.PointerUp(How::At(r, first + 160));
    CHECK(changes.size() == 2 && commits.size() == 1 && Near(commits[0], 0.80f));
}

template <class How>
void IsNotMovedFromElsewhere() {
    Stage s;
    auto& slider = s.Add(How::Place(206)).template SetRoot<typename How::Control>(0.5f);
    s.scene.Layout();
    const Rect r = slider.WindowBounds();
    int changes = 0;
    slider.onChange = [&](float) { ++changes; };
    slider.SetValue(0.6f);
    CHECK(slider.Value() == 0.6f && changes == 0);  // a setter does not call back
    s.scene.PointerDown(How::At(r, 103));
    s.scene.PointerMove(How::At(r, 143));
    const float mine = slider.Value();
    slider.SetValue(0.2f);  // what the system reports from a moment ago
    CHECK(slider.Value() == mine);
    s.scene.PointerUp(How::At(r, 143));
    slider.SetValue(0.2f);
    CHECK(slider.Value() == 0.2f);
    slider.SetValue(7);
    CHECK(slider.Value() == 1);
    slider.SetValue(std::nanf(""));
    CHECK(slider.Value() == 1);
    // Broken off by the system: it keeps what it has, says so, and listens again.
    int commits = 0;
    slider.onCommit = [&](float) { ++commits; };
    s.scene.PointerDown(How::At(r, 103));
    s.scene.PointerLost();
    CHECK(commits == 1);
    slider.SetValue(0.2f);
    CHECK(slider.Value() == 0.2f);
}

template <class How>
void TurnsByOnePercent() {
    Stage s;
    auto& slider = s.Add(How::Place(206)).template SetRoot<typename How::Control>(0.5f);
    s.scene.Layout();
    const Rect r = slider.WindowBounds();
    int changes = 0, commits = 0;
    slider.onChange = [&](float) { ++changes; };
    slider.onCommit = [&](float) { ++commits; };
    s.scene.PointerWheel(How::At(r, 20), 1);
    CHECK(Near(slider.Value(), 0.51f) && changes == 1 && commits == 1);
    s.scene.PointerWheel(How::At(r, 20), 1, true);  // that is for what scrolls to the side
    CHECK(Near(slider.Value(), 0.51f) && changes == 1);
    s.scene.PointerDown(slider.CapAt(0.51f) + r.Origin());
    s.scene.PointerWheel(slider.CapAt(0.51f) + r.Origin(), 1);  // not while it is in the hand
    CHECK(Near(slider.Value(), 0.51f));
}

// The level is drawn on a narrow strip of the control, moves by itself, and stops.
template <class How>
void DrawsOnlyItsStrip() {
    Stage s;
    Layer& layer = s.Add(How::Place(206));
    auto& slider = layer.template SetRoot<typename How::Control>(0.5f);
    s.Drawn();
    slider.SetLevel(0.5f);
    s.time += 0.005;
    s.scene.Frame();
    CHECK(layer.Dirty().Rects().size() == 1);
    const Rect drawn = layer.Dirty().Rects()[0];
    CHECK(std::min(drawn.w, drawn.h) <= 10 && std::max(drawn.w, drawn.h) >= 200);
    s.Run(1);
    CHECK(s.Still());  // the same peak for a second costs nothing
    s.Drawn();
    slider.SetLevel(0);
    CHECK(s.Run(3) > 20);  // it falls slowly, and then stops
    CHECK(s.Still());
    // Muted, it has no level and needs no frames, and can be used as before.
    slider.SetLevel(0.5f);
    slider.SetMuted(true);
    s.Run(0.1);
    slider.SetLevel(0.8f);
    CHECK(s.Still());
    const Rect r = slider.WindowBounds();
    s.Click(How::At(r, 150));
    CHECK(slider.Value() > 0.7f && slider.Muted());
}

}  // namespace

TEST(UiSliderFollowsThePointerExactlyAtEveryScale) { FollowsThePointerExactly<Lying>(); }
TEST(UiFaderFollowsThePointerExactlyAtEveryScale) { FollowsThePointerExactly<Standing>(); }
TEST(UiSliderComesToAPressBesideTheCap) { ComesToAPressBesideTheCap<Lying>(); }
TEST(UiFaderComesToAPressBesideTheCap) { ComesToAPressBesideTheCap<Standing>(); }
TEST(UiSliderInTheHandIsNotMovedFromElsewhere) { IsNotMovedFromElsewhere<Lying>(); }
TEST(UiFaderInTheHandIsNotMovedFromElsewhere) { IsNotMovedFromElsewhere<Standing>(); }
TEST(UiSliderTurnsByOnePercentOnTheWheel) { TurnsByOnePercent<Lying>(); }
TEST(UiFaderTurnsByOnePercentOnTheWheel) { TurnsByOnePercent<Standing>(); }
TEST(UiLevelOnlyDrawsItsStrip) { DrawsOnlyItsStrip<Lying>(); }
TEST(UiFaderLevelOnlyDrawsItsStrip) { DrawsOnlyItsStrip<Standing>(); }

TEST(UiSliderTrackTurnsValuesIntoPlacesAndBack) {
    for (const float length : {60.0f, 123.4f, 1000.0f}) {
        const SliderTrack t{7, length, 6};
        CHECK(Near(t.CapCenter(0), 10) && Near(t.CapCenter(1), 7 + length - 3));
        for (int i = 0; i <= 100; ++i) CHECK(Near(t.ValueAt(t.CapCenter(i / 100.0f)), i / 100.0f, 0.0001f));
        CHECK(t.ValueAt(-50) == 0 && t.ValueAt(5000) == 1);
    }
    // Shorter than its cap: nothing to choose, and nothing to divide by.
    const SliderTrack none{0, 4, 6};
    CHECK(none.ValueAt(2) == 0);
}

TEST(UiFaderFillsTheHeightItIsGiven) {
    Stage s;
    auto& column = s.Add({0, 0, 76, 200}).SetRoot<Column>();
    column.Add<Label>(L"Spotify").SetHeight(30);
    auto& fader = column.Add<Fader>(0.5f);
    fader.SetGrow(1);
    fader.SetAlign(Align::Center);
    column.Add<Label>(L"50%").SetHeight(20);
    s.scene.Layout();
    CHECK(fader.Bounds() == (Rect{18, 30, 40, 150}));
    CHECK(Near(fader.CapAt(1).y, 6) && Near(fader.CapAt(0).y, 144));
    // All of its width takes hold of it, not only the cap.
    s.scene.PointerDown({20, 30 + 6});
    CHECK(fader.Value() == 1);
    s.scene.PointerUp({20, 30 + 6});
}

TEST(UiStepByPercentLandsOnWholePercents) {
    float rest = 0;
    CHECK(Near(StepByPercent(0.41f, 1, &rest), 0.42f));
    CHECK(Near(StepByPercent(0.416f, 1, &rest), 0.43f));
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
}

TEST(UiMeterSpreadsWhatPeopleListenTo) {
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

TEST(UiLabelHasAllOfItsTextForATipWhenItIsCutShort) {
    const std::wstring words = L"a name that is far too long for the room there is";
    Stage s;
    auto& label = s.Add({10, 10, 100, LineHeight(TextStyle::Body)}).SetRoot<Label>(words);
    const auto point = [&](bool at) {
        s.scene.PointerMove(at ? Point{20, 20} : Point{300, 200});
        s.scene.Layout();
    };
    point(true);
    CHECK(label.Trimmed() && label.Tip().empty());  // it has not been asked to
    label.SetTipWhenTrimmed(true);
    point(false);
    point(true);
    CHECK(label.Tip() == words);
    label.SetText(L"short");  // under the pointer
    CHECK(label.Tip().empty());
    point(false);
    point(true);
    CHECK(!label.Trimmed() && label.Tip().empty());

    // In more lines than one, whatever fits is not cut short.
    label.SetText(words);
    label.SetWrap(true, 2);
    label.GetLayer()->SetBounds({10, 10, 400, 2 * LineHeight(TextStyle::Body)});
    s.scene.Layout();
    CHECK(!label.Trimmed());
    label.GetLayer()->SetBounds({10, 10, 60, 2 * LineHeight(TextStyle::Body)});
    s.scene.Layout();
    CHECK(label.Trimmed());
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
