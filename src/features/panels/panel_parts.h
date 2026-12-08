// Views that the panels which listen or record are put together from.
#pragma once

#include <functional>
#include <string>

#include "features/panels/listening.h"
#include "ui/canvas.h"
#include "ui/controls.h"
#include "ui/picture.h"
#include "ui/scene.h"
#include "ui/scroll.h"

namespace mixbar {

// Calls `tick` again and again for as long as it is in a scene, each time after as many seconds as `tick`
// said. That makes it the clock of a panel: there is none while the panel cannot be seen. Takes no room.
class Ticker : public ui::View {
public:
    explicit Ticker(std::function<double()> tick) : tick_(std::move(tick)) {}
    void Soon();  // now, instead of when it was due

protected:
    ui::Size OnMeasure(ui::Size) override { return {}; }
    void OnAttached() override;
    void OnReset() override;

private:
    void Arm(double seconds);

    const std::function<double()> tick_;
    ui::Scene::Timer timer_ = 0;
};

// A list that knows whether somebody is about to click in it.
class CalmList : public ui::List {
public:
    CalmList();
    // The pointer is on it and has moved or pressed within the last seconds. One that was left lying there does
    // not count: the rows would never find their order.
    bool InUse() const;

protected:
    void OnMove(const ui::PointerEvent& e) override;
    bool OnWheel(const ui::PointerEvent& e, float notches) override;

private:
    double used_ = -1e9;
};

// A program in a list: its icon, its name, something about it, and a button that mutes it. What goes below
// the name, over the same width in every row, is added to Middle().
class HeardRow : public ui::ListRow {
public:
    // From the edges of the row to Middle().
    static constexpr float kLeft = 10 + 28 + 12, kRight = 6 + ui::theme::kControlHeight + 12;

    HeardRow();

    std::function<void()> onMute;
    void Bind(const audio::Source& who, ProgramMutes::State mute);

protected:
    ui::Column& Middle() { return *middle_; }
    ui::Row& NameLine() { return *line_; }  // ends with the name, which gives way

private:
    ui::Picture* icon_;
    ui::View* bell_;  // instead of the icon for the system sounds, which are no program
    ui::Column* middle_;
    ui::Row* line_;
    ui::Label* name_;
    ui::IconButton* mute_;
};

// In the middle of the panel when there is nothing to list: what that means, and what to do about it.
class EmptyNote : public ui::Column {
public:
    EmptyNote();
    void Set(wchar_t glyph, const std::wstring& title, const std::wstring& text);

private:
    ui::Icon* glyph_;
    ui::Label* title_;
    ui::Label* text_;
};

class RecordingSign;

// At the foot of a panel that records: the sign that it does, since when, what it records and what ends that.
class RecordingNote : public ui::Column {
public:
    RecordingNote();
    // Without `on` the sign is a ring: nothing can be recorded at the moment.
    void Set(const std::wstring& status, const std::wstring& text, bool on);

private:
    RecordingSign* sign_;
    ui::Label* status_;
    ui::Label* text_;
};

// The sign for "this is being recorded": a dot in the one colour that is not the accent.
class RecordingSign : public ui::View {
public:
    void SetOn(bool on);  // else a ring: turned on, but nothing is recorded at the moment

protected:
    ui::Size OnMeasure(ui::Size) override { return {10, 10}; }
    void Paint(ui::Canvas& canvas) override;

private:
    bool on_ = true;
};

// Fills a stretch of time nothing is known about, because nobody was recording yet. It must not look like silence.
void PaintUnknown(ui::Canvas& canvas, const ui::Rect& r);

}  // namespace mixbar
