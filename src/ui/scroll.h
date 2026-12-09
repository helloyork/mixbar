// Content that is larger than the room for it, and lists that are refreshed while they are in use.
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "ui/layout.h"
#include "ui/motion.h"

namespace mixbar::ui {

// What the two below share: content that is moved by the mouse wheel, a touchpad, or the thin bar at the far edge, which
// is drawn over the content while the pointer is here. One at the lower edge is there before that too, fainter: that a
// list goes on below is what people expect, that it goes on to the side is not.
class Scroller : public View {
public:
    float Offset() const;       // how far the content has moved up, or to the left, now
    float MaxOffset() const;    // 0 when everything fits
    void ScrollTo(float offset, bool smooth = false);
    void ScrollIntoView(const View& view, bool smooth = false);
    // What the mouse wheel does on it, for a view round it that passes on its own. False when everything fits.
    bool Turn(float notches);

protected:
    Scroller(Stack::Direction direction, std::unique_ptr<Stack> content);

    Size OnMeasure(Size available) override;
    void OnLayout() override;
    void PaintOver(Canvas& canvas) override;
    View* HitTest(Point p) override;
    bool TakesPointer() const override { return true; }
    Point ContentOffset() const override;
    void OnHoverChanged() override;
    void OnMove(const PointerEvent& e) override;
    void OnPress(const PointerEvent& e) override;
    void OnDrag(const PointerEvent& e) override;
    void OnRelease(const PointerEvent& e) override;
    void OnCancel() override;
    void OnReset() override;
    bool OnWheel(const PointerEvent& e, float notches) override;
    void OnFrame(double now) override;

private:
    bool Scrolls() const { return MaxOffset() > 0; }
    float Along(Point p) const { return across_ ? p.x : p.y; }  // the way it scrolls
    float Room() const { return across_ ? Bounds().w : Bounds().h; }
    Size Unlimited(Size s) const { return across_ ? Size{kUnbounded, s.h} : Size{s.w, kUnbounded}; }
    Rect Bar() const;  // where it is for the pointer
    bool OnBar(Point p) const { return Scrolls() && Bar().Contains(p); }
    Rect Thumb() const;
    float Rest() const { return across_ ? 0.6f : 0.0f; }  // what is left of the bar without the pointer
    void MoveBar(Transition& value, float to, float seconds);

    const bool across_;
    Stack* content_;
    float length_ = 0;  // of the content
    Transition offset_, barShown_, barWide_;
    float shownOffset_ = 0;  // as it was last drawn
    bool dragging_ = false;
    float grab_ = 0;         // from where the thumb begins to the pointer
};

// A column that scrolls, with the bar at the right edge. Put the content in Content().
class ScrollView : public Scroller {
public:
    ScrollView() : Scroller(Stack::Direction::Down, std::make_unique<Column>()) {}
    Column& Content() const { return static_cast<Column&>(*Children().front()); }
};

// A row that scrolls, with the bar at the lower edge. It takes the wheel as it comes, and what is in it does so first;
// with Shift, or with a wheel that goes to the sides, it scrolls wherever the pointer is.
class SideScrollView : public Scroller {
public:
    SideScrollView() : Scroller(Stack::Direction::Across, std::make_unique<Row>()) {}
    Row& Content() const { return static_cast<Row&>(*Children().front()); }
};

// Children of a view that last as long as what they show.
//
// Give Sync the items as often as you like (ten times a second, from a callback of one of the children). A
// child stays the same object for as long as its key is there, and is only told the new data, so
// the pointer on it, a drag on its slider and a highlight that is fading all go on. Children for new keys
// are made, those without one are removed, and the order follows the items. They come first in the view: whatever else is
// in it stays behind them.
//
//   list.Sync<ProgramRow>(programs, [](const Program& p) { return p.path; },
//                         [this](ProgramRow& row, const Program& p) { row.Bind(p); });
class Keyed {
public:
    explicit Keyed(View& in) : in_(in) {}

    template <class RowT, class Item, class KeyOf, class Bind>
    void Sync(const std::vector<Item>& items, KeyOf keyOf, Bind bind) {
        std::vector<std::wstring> keys;
        keys.reserve(items.size());
        for (const Item& item : items) keys.push_back(keyOf(item));
        Sync(keys, [] { return std::make_unique<RowT>(); },
             [&](View& row, size_t i) { bind(static_cast<RowT&>(row), items[i]); });
    }
    // The same without templates. Two items with the same key are two children.
    void Sync(const std::vector<std::wstring>& keys, const std::function<std::unique_ptr<View>()>& make,
              const std::function<void(View& row, size_t index)>& bind);

    View* RowFor(const std::wstring& key) const;
    size_t Count() const { return rows_.size(); }

private:
    struct Entry {
        std::wstring key;
        View* row;
    };
    View& in_;
    std::vector<Entry> rows_;  // in the order of the view's children
};

// Columns side by side, scrolling.
class SideList : public SideScrollView, public Keyed {
public:
    SideList() : Keyed(Content()) {}
};

// Rows one below the other, scrolling.
class List : public ScrollView, public Keyed {
public:
    List() : Keyed(Content()) {}
};

// Tiles side by side in as many lines as it takes, scrolling. Put what is not an item (a tile that adds one) in Tiles().
class TileList : public ScrollView, public Keyed {
public:
    TileList(float least, float height) : TileList(nullptr, least, height) {}
    Grid& Tiles() const { return *grid_; }

private:
    TileList(std::nullptr_t, float least, float height) : Keyed(Content().Add<Grid>(least, height)) {
        grid_ = static_cast<Grid*>(Content().Children().front().get());
    }
    Grid* grid_;
};

// What a list is made of: a Row, or a Column for a SideList, that lights up under the pointer, and can be marked as the
// one that is current. With onClick, all of it that is not a control of its own is also something to press.
class ListRow : public Stack {
public:
    explicit ListRow(float gap = 0, Direction direction = Direction::Across) : Stack(direction) { SetGap(gap); }
    void SetCurrent(bool current);
    bool Current() const { return current_; }
    std::function<void()> onClick;

protected:
    bool TakesPointer() const override { return true; }
    void Paint(Canvas& canvas) override;
    void OnHoverChanged() override;
    void OnPress(const PointerEvent& e) override;
    void OnDrag(const PointerEvent& e) override;
    void OnRelease(const PointerEvent& e) override;
    void OnCancel() override { SetDown(false); }
    void OnReset() override { SetDown(false); }
    void OnFrame(double now) override;

private:
    void SetDown(bool down);

    Transition light_;
    bool current_ = false;
    bool down_ = false;  // pressed, and the pointer still on it
};

}  // namespace mixbar::ui
