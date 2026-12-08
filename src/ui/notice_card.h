// The notice card on screen: what Services::notices is.
//
// It sits at the bottom centre of the work area, above the taskbar, rises in, stays for a moment and
// fades. A new notice while it is there changes what it says and starts the moment again, without another
// entrance; of several in quick succession, the last stays. The mouse goes through it. DWM runs its
// movements; the process draws it once.
#pragma once

#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/notice.h"
#include "ui/picture.h"
#include "ui/window.h"

namespace mixbar::ui {

// The card itself: [icon] title over text [glyph]. Without an icon the glyph is in its place.
class NoticeView : public Card {
public:
    NoticeView();
    void Set(const Notice& notice);

private:
    class Badge : public View {
    public:
        void Set(wchar_t glyph, Notice::Tone tone);

    protected:
        void Paint(Canvas& canvas) override;

    private:
        wchar_t glyph_ = 0;
        Notice::Tone tone_ = Notice::Tone::Plain;
    };

    Picture* icon_;
    Badge* lead_;  // the glyph when there is no icon
    Label* title_;
    Label* text_;
    Badge* badge_;
};

class NoticeCard : public Notices {
public:
    // Nothing is made before the first notice. After a notice has gone there is no timer, no frame and no
    // surface; the window and the software device stay, so that the next one is there at once.
    void Show(const Notice& notice) override;
    bool Visible() const { return window_ && window_->Shown(); }
    // How long a notice stays once it has arrived, in seconds: longer when there is more to read.
    static float Hold(const Notice& notice);

private:
    void Display(const Notice& notice);
    void Leave();

    std::unique_ptr<Window> window_;
    Layer* layer_ = nullptr;
    NoticeView* view_ = nullptr;
    Scene::Timer timer_ = 0;
    HMONITOR monitor_ = nullptr;
};

}  // namespace mixbar::ui
