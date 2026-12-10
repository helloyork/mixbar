// The controls. Each is a View with a few setters, which never call back, and callbacks for what the
// user does. They size themselves; put them in a Row or a Column.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "ui/motion.h"
#include "ui/text.h"
#include "ui/theme.h"
#include "ui/view.h"

namespace mixbar::ui {

// ---- Text and icons

// One line, which ends in an ellipsis where it does not fit; or wrapped over as many as it needs. Next
// to other things in a Row, give it SetGrow(1), so that it is the one that gives way.
class Label : public View {
public:
    explicit Label(std::wstring text = {}, TextStyle style = TextStyle::Body);

    void SetText(std::wstring text);
    const std::wstring& Text() const { return text_.Text(); }
    void SetStyle(TextStyle style);
    void SetColor(Color color);  // else kText, and kTextDim for a Caption
    void SetWrap(bool wrap, int maxLines = 0);  // see TextBlock; where there is a limit, fewer in a box that is lower
    void SetTextAlign(TextAlign align);
    // Whether it is cut short in the room it has been given.
    bool Trimmed() const;
    // Takes the pointer, and has all of the text for its tip when it is cut short.
    void SetTipWhenTrimmed(bool tips) { tips_ = tips; }

protected:
    Size OnMeasure(Size available) override;
    void Paint(Canvas& canvas) override;
    bool TakesPointer() const override { return tips_; }
    void OnHoverChanged() override;

private:
    TextBlock text_;
    std::optional<Color> color_;
    bool wrap_ = false, tips_ = false;
    int maxLines_ = 0;
};

// A glyph by its code point in Segoe Fluent Icons.
class Icon : public View {
public:
    explicit Icon(wchar_t glyph = 0, float size = theme::kIcon, Color color = theme::kText);
    void SetGlyph(wchar_t glyph);
    // A letter or two drawn in place of the glyph, as large as the glyph would look (Solo's S). Empty for the glyph.
    void SetIconText(std::wstring text);
    void SetColor(Color color);

protected:
    Size OnMeasure(Size) override { return {size_, size_}; }
    void Paint(Canvas& canvas) override;

private:
    wchar_t glyph_;
    std::wstring text_;
    float size_;
    Color color_;
};

// ---- Things to press

// What all of them share: a click is a press and a release on the same view; leaving it with the button
// down takes the press back. The highlight is there in the first frame and fades when the pointer goes.
class Pressable : public View {
public:
    std::function<void()> onClick;

protected:
    bool TakesPointer() const override { return true; }
    void OnHoverChanged() override;
    void OnPress(const PointerEvent& e) override;
    void OnDrag(const PointerEvent& e) override;
    void OnRelease(const PointerEvent& e) override;
    void OnCancel() override;
    void OnReset() override;
    void OnFrame(double now) override;
    // A click, before onClick is called.
    virtual void OnClick() {}

    float Light() const { return light_.At(Now()); }  // 0 at rest, 1 under the pointer
    bool Down() const { return down_; }               // pressed, and the pointer still on it
    // The fill for this state, from one that is there at rest.
    Color Surface(Color rest, Color hover, Color press) const;

private:
    Transition light_;
    bool down_ = false;
};

// A button with an icon and nothing else: 32 by 32, or as SetSize says.
class IconButton : public Pressable {
public:
    explicit IconButton(wchar_t glyph = 0, float glyphSize = theme::kIcon);
    void SetGlyph(wchar_t glyph);
    // A letter or two as the icon, in place of the glyph and as large as it would look (Solo's S). Empty for the glyph.
    void SetIconText(std::wstring text);
    const std::wstring& IconText() const { return text_; }
    // For a button that is also a state: something is on (the accent) or silenced (kOff). The icon takes
    // the colour and the button a trace of it. Change the glyph as well, so colour is not all there is.
    void SetTint(std::optional<Color> tint);
    // For one that is in every row, or that is seldom needed: faint until the pointer is on it. A tint wins.
    void SetQuiet(bool quiet);
    // For one that lies on a colour, where white may not be seen: the icon, and what lights up behind it.
    void SetInk(std::optional<Color> ink);
    // Filled with the accent: something that is on, or what the panel is for. Grey while it cannot be used. Wins over
    // both.
    void SetFilled(bool filled);
    bool Filled() const { return filled_; }
    void SetRound(bool round);

protected:
    Size OnMeasure(Size) override { return {theme::kControlHeight, theme::kControlHeight}; }
    void Paint(Canvas& canvas) override;

private:
    // The glyph or the text. `inTheMiddle`: what the glyph draws, rather than its square, in the middle of r.
    void PaintIcon(Canvas& canvas, const Rect& r, Color c, bool inTheMiddle);

    wchar_t glyph_;
    std::wstring text_;
    float glyphSize_;
    std::optional<Color> tint_, ink_;
    bool quiet_ = false, filled_ = false, round_ = false;
};

class Button : public Pressable {
public:
    enum class Kind {
        Normal,
        Main,  // what the panel is for: large and in the accent colour. One at most, and as wide as the panel
    };
    explicit Button(std::wstring text, Kind kind = Kind::Normal, wchar_t glyph = 0);
    void SetText(std::wstring text);

protected:
    Size OnMeasure(Size available) override;
    void Paint(Canvas& canvas) override;

private:
    TextBlock text_;
    Kind kind_;
    wchar_t glyph_;
};

// A switch. Its label is a Label next to it.
class Toggle : public Pressable {
public:
    explicit Toggle(bool on = false) : on_(on), knob_(on ? 1.0f : 0.0f) {}
    void SetOn(bool on);
    bool On() const { return on_; }
    std::function<void(bool on)> onChange;

protected:
    Size OnMeasure(Size) override;
    void Paint(Canvas& canvas) override;
    void OnClick() override;
    void OnFrame(double now) override;

private:
    void Move(bool on);

    bool on_;
    Transition knob_;
};

// ---- Sliders

// Where the cap of a slider is for a value, and the other way round. In DIPs along the slider, from the end where it
// is at nothing.
struct SliderTrack {
    float start = 0, length = 0;  // the whole track
    float cap = 0;                // how long the cap is: its middle travels the track less half a cap at each end

    float Travel() const { return std::max(0.0f, length - cap); }
    float CapCenter(float value) const { return start + cap / 2 + value * Travel(); }
    float ValueAt(float center) const {
        return Travel() > 0 ? std::clamp((center - start - cap / 2) / Travel(), 0.0f, 1.0f) : 0;
    }
};

// `notches` of the mouse wheel from `value`, at one percent each. Lands on whole percents: from 41.6%
// one notch up is 43%, and one down 41%. Parts of a notch are collected in `remainder`.
float StepByPercent(float value, float notches, float* remainder);

// From 0 at the left to 1 at the right. Pressing the cap takes hold of it where it was touched; pressing beside it brings
// it there and goes on as a drag. While it is held, the value is exactly where the pointer is, and
// SetValue does nothing: what the system reports back from a moment ago does not pull it out of the hand.
class Slider : public View {
public:
    explicit Slider(float value = 0);

    void SetValue(float value);
    float Value() const { return value_; }
    std::function<void(float value)> onChange;  // with every movement
    std::function<void(float value)> onCommit;  // when it is let go, and after each turn of the wheel
    // What the mouse wheel does on it, for a view round it that passes on its own.
    void Turn(float notches);
    // A slider that has no effect at the moment: grey, and still to be used.
    void SetMuted(bool muted);
    bool Muted() const { return muted_; }

    // Where the track and the cap are now, for tests and for views drawn around a slider.
    virtual SliderTrack Track() const;
    virtual Point CapAt(float value) const;  // the cap's middle, in the slider's coordinates

protected:
    Size OnMeasure(Size available) override;
    void Paint(Canvas& canvas) override;
    bool TakesPointer() const override { return true; }
    void OnHoverChanged() override;
    void OnPress(const PointerEvent& e) override;
    void OnDrag(const PointerEvent& e) override;
    void OnRelease(const PointerEvent& e) override;
    void OnCancel() override;
    void OnReset() override;
    bool OnWheel(const PointerEvent& e, float notches) override;
    void OnFrame(double now) override;

    virtual float Along(Point p) const { return p.x; }  // as Track counts
    virtual Rect TrackRect() const;
    // Draws the part of the track below the value; `r` is what there is room for.
    virtual void PaintFill(Canvas& canvas, const Rect& r);
    float Light() const { return light_.At(Now()); }  // 0 at rest, 1 under the pointer
    float Hold() const { return hold_.At(Now()); }    // 1 while it is in the hand

private:
    void Follow(float value);
    void MoveCap(Transition& value, float to, float seconds);

    float value_;
    bool dragging_ = false;
    float grab_ = 0;  // from the cap's middle to the pointer
    float wheelRemainder_ = 0;
    bool muted_ = false;
    Transition light_, hold_;
    bool capMoving_ = false;
};

// How much of a meter a peak fills. Both from 0 to 1; the peak is linear, as Windows reports it. The root
// spreads what people listen to (peaks of 0.05 to 0.5) over most of the bar.
float MeterLength(float peak);

// A volume slider that shows what the program is playing: the part below the cap is dim, and the sound
// lights it up from the left. Full volume and full sound reach the cap.
class LevelSlider : public Slider {
public:
    using Slider::Slider;

    // The program's peak before its own volume, as IAudioMeterInformation reports it for a session. Call
    // it as often as there is something new. It rises at once and falls smoothly, on frames that stop
    // when it has arrived.
    void SetLevel(float peak);
    void SetMuted(bool muted);  // and without a level

protected:
    void PaintFill(Canvas& canvas, const Rect& r) override;
    void OnFrame(double now) override;
    void OnReset() override;
    float Level() const { return level_; }  // how much of the part below the cap is lit

private:
    float target_ = 0, level_ = 0;
    double last_ = 0;  // when level_ was last moved
    bool levelMoving_ = false;
};

// The same standing up, as on a mixing desk: nothing at the bottom, a cap wide enough to take hold of, and the sound
// rising towards it. It is as high as it is given: let it grow in a Column.
class Fader : public LevelSlider {
public:
    using LevelSlider::LevelSlider;

    // For something that has no meter: all that is below the cap is lit, as with a plain slider.
    void SetMetered(bool metered);

    SliderTrack Track() const override;
    Point CapAt(float value) const override;

protected:
    Size OnMeasure(Size available) override;
    void Paint(Canvas& canvas) override;
    float Along(Point p) const override { return Bounds().h - p.y; }
    Rect TrackRect() const override;

private:
    bool metered_ = true;
};

// ---- Choices

struct Choice {
    std::wstring text;
    wchar_t glyph = 0;
    bool operator==(const Choice&) const = default;
};

// A few choices side by side, one of them taken. Chooses on the press, not the release.
class Segmented : public View {
public:
    explicit Segmented(std::vector<Choice> choices = {}, int selected = 0);
    void SetChoices(std::vector<Choice> choices);
    void SetSelected(int selected);
    int Selected() const { return selected_; }
    std::function<void(int selected)> onSelect;

protected:
    Size OnMeasure(Size available) override;
    void Paint(Canvas& canvas) override;
    bool TakesPointer() const override { return true; }
    void OnHoverChanged() override;
    void OnMove(const PointerEvent& e) override;
    void OnPress(const PointerEvent& e) override;
    void OnFrame(double now) override;

private:
    int At(Point p) const;
    Rect Segment(float index) const;

    std::vector<Choice> choices_;
    std::vector<TextBlock> texts_;
    int selected_;
    int hot_ = -1;
    Transition pill_;  // the selected one's index, on its way from the last
};

// A large thing to press, with whatever is put in it: one device, one widget. Lay them out in a Grid.
class Tile : public Pressable {
public:
    enum class Mark {
        None,
        Chosen,   // the one that is in use: filled with the accent. What is on it takes Ink() for its colour
        Selected,  // the one whose settings are open: outlined
    };
    void SetMark(Mark mark);
    Mark GetMark() const { return mark_; }
    void SetFaint(bool faint);  // there, but left out of something

protected:
    void Paint(Canvas& canvas) override;
    // For text and icons on it, the main ones and the rest.
    Color Ink() const;
    Color InkDim() const;
    // The mark or the faintness is another: colour again what is on it.
    virtual void OnLook() {}

private:
    Mark mark_ = Mark::None;
    bool faint_ = false;
};

// One of many. The list opens in the same window, on the press: the button can be held, dragged to an
// entry and let go there, or clicked and an entry clicked after it.
class DropDown : public Pressable {
public:
    explicit DropDown(std::vector<Choice> choices = {}, int selected = -1);
    ~DropDown() override;
    void SetChoices(std::vector<Choice> choices);  // closes the list if they differ
    void SetSelected(int selected);                // -1: none
    int Selected() const { return selected_; }
    const std::wstring& Text() const { return text_.Text(); }  // what it says: the selected entry
    bool IsOpen() const { return open_; }
    void SetPlaceholder(std::wstring text);        // shown while nothing is selected
    // For a title bar: lower, without an outline, and only as wide as what is selected. Limit that with SetMaxWidth.
    void SetCompact(bool compact);
    std::function<void(int selected)> onSelect;

protected:
    Size OnMeasure(Size available) override;
    void Paint(Canvas& canvas) override;
    void OnPress(const PointerEvent& e) override;
    void OnReset() override;

private:
    void Open();
    void CloseList();
    void Choose(int index);
    void ShowSelected();

    std::vector<Choice> choices_;
    int selected_;
    std::wstring placeholder_;
    TextBlock text_;
    bool open_ = false;
    bool compact_ = false;
};

}  // namespace mixbar::ui
