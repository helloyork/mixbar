// Content that is higher than the room for it, and lists that are refreshed while they are in use.
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "ui/layout.h"
#include "ui/motion.h"

namespace mixbar::ui {

// A column that scrolls: mouse wheel, touchpad, or the thin bar at the right edge, which is drawn over
// the content and only while the pointer is here. Put the content in Content().
class ScrollView : public View {
public:
    ScrollView();

    Column& Content() const { return *content_; }

    float Offset() const;       // how far the content has moved up, now
    float MaxOffset() const;    // 0 when everything fits
    void ScrollTo(float offset, bool smooth = false);
    void ScrollIntoView(const View& view, bool smooth = false);

protected:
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
    bool OnBar(Point p) const;
    Rect Thumb() const;
    void MoveBar(Transition& value, float to, float seconds);

    Column* content_;
    float contentHeight_ = 0;
    Transition offset_, barShown_, barWide_;
    float shownOffset_ = 0;  // as it was last drawn
    bool dragging_ = false;
    float grab_ = 0;         // from the thumb's top to the pointer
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

// What a list is made of: a Row that lights up under the pointer, and can be marked as the one that is
// current. With onClick, all of it that is not a control of its own is also something to press.
class ListRow : public Row {
public:
    explicit ListRow(float gap = 0) : Row(gap) {}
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
