// Views that arrange other views: rows and columns, and the body of a panel.
#pragma once

#include <string>

#include "ui/theme.h"
#include "ui/view.h"

namespace mixbar::ui {

class Label;

// Children one after the other. Those with SetGrow share the room the others leave; when there is too
// little, they give way first. A hidden child leaves no gap.
class Stack : public View {
public:
    enum class Direction { Across, Down };
    explicit Stack(Direction direction) : direction_(direction) {}

    void SetGap(float gap);
    void SetPadding(const Insets& padding);
    const Insets& Padding() const { return padding_; }

protected:
    Size OnMeasure(Size available) override;
    void OnLayout() override;

private:
    const Direction direction_;
    float gap_ = 0;
    Insets padding_;
};

// From left to right. Children keep their height and are centred, unless SetAlign says otherwise.
class Row : public Stack {
public:
    explicit Row(float gap = 0) : Stack(Direction::Across) { SetGap(gap); }
};

// From top to bottom. Children fill the width, unless they have one, or SetAlign says otherwise.
class Column : public Stack {
public:
    explicit Column(float gap = 0) : Stack(Direction::Down) { SetGap(gap); }
};

// Takes the room that is left, which pushes what follows to the far side.
class Spacer : public View {
public:
    Spacer() { SetGrow(1); }
};

// A hairline, across a Column.
class Divider : public View {
protected:
    Size OnMeasure(Size available) override;
    void Paint(Canvas& canvas) override;
};

// What a panel shows when it has nothing to show: a few words, in the middle of whatever room it gets.
class Placeholder : public View {
public:
    explicit Placeholder(std::wstring text = {});
    void Set(std::wstring text);
    const std::wstring& Text() const;

protected:
    Size OnMeasure(Size available) override;
    void OnLayout() override;

private:
    Label* text_;
};

// Children of the same size in lines of as many as there is room for: at least `least` wide, sharing the rest, and
// `height` high. One that is hidden leaves no hole.
class Grid : public View {
public:
    Grid(float least, float height, float gap = theme::kGap) : least_(least), height_(height), gap_(gap) {}
    int Columns(float width) const;

protected:
    Size OnMeasure(Size available) override;
    void OnLayout() override;

private:
    const float least_, height_, gap_;
};

// The body of a panel, a popup or a card, with its content in a column. Give the layer it fills an
// Outset of shadow.Extent(), or the shadow ends at the layer's edge.
class Card : public Column {
public:
    Card(Color fill, float radius, const Shadow& shadow) : fill_(fill), radius_(radius), shadow_(shadow) {}
    Card() : Card(theme::kBody, theme::kRadiusPanel, theme::kPanelShadow) {}
    const Shadow& GetShadow() const { return shadow_; }

protected:
    void Paint(Canvas& canvas) override;
    float PaintOutset() const override { return shadow_.Extent(); }
    // Takes the pointer, so that a press between two controls is a press on the panel.
    bool TakesPointer() const override { return true; }

private:
    Color fill_;
    float radius_;
    Shadow shadow_;
};

}  // namespace mixbar::ui
