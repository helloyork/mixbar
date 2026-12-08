// These measure real text with DirectWrite, which needs no desktop. They compare texts with each other,
// not with numbers: fonts differ from one Windows to the next.
#include <algorithm>

#include "check.h"
#include "ui/controls.h"
#include "ui/notice_card.h"
#include "ui_stage.h"

using namespace mixbar::ui;

namespace {

const std::wstring kNames[] = {
    L"Spotify",
    L"网易云音乐",
    L"名字特别特别长的一个播放器：终极豪华年度完整版，带全部资料片和原声音乐",
    L"A Program With a Remarkably Long Name That Nobody Could Ever Fit Into a Panel (64-bit, Beta)",
    L"混排 Mixed 名字 Name 再长一点 even longer 还要长 and then some 直到放不下为止 until it is cut",
    L"Onewordthatgoesonandonwithoutasinglespacewhereitcouldbebroken_v2.13.4.exe",
    L"两行\r\n标题\t带制表符",
    L"",
};

}  // namespace

TEST(UiLongNamesGiveWayToWhatIsNextToThem) {
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
        for (const float width : {380.0f, 260.0f, 140.0f}) {
            for (const std::wstring& name : kNames) {
                Stage s(scale);
                auto& row = s.Add({0, 0, width, 40}).SetRoot<Row>(8.0f);
                row.SetPadding({10, 0});
                auto& icon = row.Add<Icon>(wchar_t(0xE767), 20.0f);
                auto& label = row.Add<Label>(name);
                label.SetGrow(1);
                auto& percent = row.Add<Label>(L"100%", TextStyle::Caption);
                auto& mute = row.Add<IconButton>(wchar_t(0xE767));
                s.scene.Layout();
                // The others are whole and where they belong; the name has what is left, and no more.
                CHECK(Near(icon.Bounds().w, 20, 1 / scale));
                CHECK(Near(mute.Bounds().w, 32, 1 / scale) && Near(mute.Bounds().Right(), width - 10, 1 / scale));
                CHECK(percent.Bounds().w > 15 && percent.Bounds().Right() <= mute.Bounds().x);
                CHECK(label.Bounds().x >= icon.Bounds().Right() && label.Bounds().Right() <= percent.Bounds().x);
                for (const View* v : {static_cast<View*>(&icon), static_cast<View*>(&label), static_cast<View*>(&percent), static_cast<View*>(&mute)}) {
                    const Rect& b = v->Bounds();
                    CHECK(OnPixel(b.x, scale) && OnPixel(b.y, scale) && OnPixel(b.Right(), scale) && OnPixel(b.Bottom(), scale));
                }
            }
        }
    }
}

TEST(UiOneLineIsOneLineHighInAnyScript) {
    for (const TextStyle style : {TextStyle::Caption, TextStyle::Body, TextStyle::Strong, TextStyle::Title, TextStyle::Value})
        for (const std::wstring& name : kNames) {
            TextBlock t(name, style);
            CHECK(Near(t.Measure(kUnbounded).h, LineHeight(style), 0.01f));
            CHECK(Near(t.Measure(80).h, LineHeight(style), 0.01f));
            CHECK(t.Measure(80).w <= 80);
        }
}

TEST(UiTextIsCutOnlyWhereItHasTo) {
    for (const std::wstring& name : kNames) {
        if (name.empty()) continue;
        TextBlock t(name, TextStyle::Body);
        const float w = t.Measure(kUnbounded).w;
        t.Layout(w);
        CHECK(!t.Trimmed());
        t.Layout(w - 0.6f);  // what rounding to pixels can take
        CHECK(!t.Trimmed());
        t.Layout(w - 3);
        CHECK(t.Trimmed());
        DWRITE_TEXT_METRICS m{};
        t.Layout(60)->GetMetrics(&m);
        CHECK(m.width <= 60.01f && m.lineCount == 1);
    }
}

TEST(UiWrappedTextTakesTheLinesItNeeds) {
    Stage s;
    auto& column = s.Add({0, 0, 200, 300}).SetRoot<Column>(4.0f);
    auto& shortOne = column.Add<Label>(L"很短", TextStyle::Caption);
    auto& longOne = column.Add<Label>(kNames[4] + kNames[2], TextStyle::Caption);
    auto& below = column.Add<Label>(L"下面");
    shortOne.SetWrap(true);
    longOne.SetWrap(true);
    s.scene.Layout();
    const float line = LineHeight(TextStyle::Caption);
    CHECK(Near(shortOne.Bounds().h, line));
    const float lines = longOne.Bounds().h / line;
    CHECK(lines >= 3 && Near(lines, std::round(lines)));
    CHECK(below.Bounds().y == longOne.Bounds().Bottom() + 4);
    // Wider: fewer lines, and what is below comes up.
    s.scene.Layers()[0]->SetBounds({0, 0, 390, 300});
    s.scene.Layout();
    CHECK(longOne.Bounds().h / line < lines);
    CHECK(below.Bounds().y == longOne.Bounds().Bottom() + 4);
}

TEST(UiStacksShareWhatIsLeft) {
    Stage s;
    auto& row = s.Add({0, 0, 320, 50}).SetRoot<Row>(10.0f);
    auto& fixed = row.Add<Probe>(40.0f, 20.0f);
    auto& one = row.Add<Probe>(-1.0f, 20.0f);
    auto& hidden = row.Add<Probe>(100.0f, 20.0f);
    auto& three = row.Add<Probe>(-1.0f, 20.0f);
    one.SetGrow(1);
    three.SetGrow(3);
    hidden.SetVisible(false);
    s.scene.Layout();
    CHECK((fixed.Bounds() == Rect{0, 15, 40, 20}));  // across, in the middle
    CHECK((one.Bounds() == Rect{50, 15, 65, 20}));
    CHECK((three.Bounds() == Rect{125, 15, 195, 20}));
    hidden.SetVisible(true);
    s.scene.Layout();
    CHECK(three.Bounds().Right() == 320 && hidden.Bounds().w == 100);
    fixed.SetAlign(Align::End);
    three.SetMargin({5, 0, 15, 0});
    s.scene.Layout();
    CHECK(fixed.Bounds().y == 30 && three.Bounds().Right() == 305);
}

TEST(UiTooLittleRoomIsNotNegative) {
    Stage s;
    auto& row = s.Add({0, 0, 60, 10}).SetRoot<Row>(10.0f);
    row.SetPadding(8);
    for (int i = 0; i < 4; ++i) row.Add<Button>(L"按钮");
    auto& grows = row.Add<Label>(L"名字");
    grows.SetGrow(1);
    s.scene.Layout();
    for (auto& c : row.Children()) CHECK(c->Bounds().w >= 0 && c->Bounds().h >= 0);
    CHECK(grows.Bounds().w == 0);
}

TEST(UiNeighboursTouchAtEveryScale) {
    for (const float scale : {1.25f, 1.5f, 1.75f, 2.25f}) {
        Stage s(scale);
        auto& column = s.Add({0, 0, 101, 301}).SetRoot<Column>();
        std::vector<Probe*> rows;
        for (int i = 0; i < 7; ++i) {
            rows.push_back(&column.Add<Probe>());
            rows.back()->SetGrow(1);
        }
        s.scene.Layout();
        for (size_t i = 1; i < rows.size(); ++i) CHECK(Near(rows[i]->Bounds().y, rows[i - 1]->Bounds().Bottom()));
        CHECK(OnPixel(rows[3]->Bounds().y, scale));
    }
}

TEST(UiNoticeCardFitsWhatItSays) {
    const auto fits = [](float scale, float most, const Notice& notice) {
        Stage s(scale, {640, 120});
        Layer& layer = s.Add({0, 0, 10, 10});
        auto& view = layer.SetRoot<NoticeView>();
        view.Set(notice);
        const Size size = layer.Measure({most, 100});
        CHECK(size.w >= 200 && size.w <= std::min(most, 480.0f) && size.h == 64);
        layer.SetBounds({0, 0, size.w, size.h});
        s.scene.Layout();
        // Nothing in the row sticks out of the card, at either end.
        const View& row = *view.Children()[0];
        for (auto& c : row.Children())
            if (c->Visible()) CHECK(c->Bounds().x >= 13 && c->Bounds().Right() <= size.w - 13);
    };
    for (const float scale : {1.0f, 1.5f, 2.0f})
        for (const float most : {640.0f, 300.0f})
            for (const std::wstring& title : kNames)
                for (const std::wstring& text : {std::wstring(L"已静音"), kNames[3], std::wstring()})
                    for (const wchar_t* icon : {L"C:\\no-such-program.exe", L""})
                        fits(scale, most, {title, text, icon, 0xE74F, Notice::Tone::Off});
}

TEST(UiPlaceholderIsInTheMiddleAndGivesUpWhatHasNoRoom) {
    Stage s(1, {400, 400});
    Layer& layer = s.Add({0, 0, 300, 300});
    auto& view = layer.SetRoot<Placeholder>(wchar_t(0xE7F5), L"没有可用的输出设备", L"连接扬声器或耳机后会出现在这里。");
    s.scene.Layout();
    const View &icon = *view.Children()[0], &text = *view.Children()[1], &detail = *view.Children()[2];
    CHECK(icon.Bounds().h > 0 && text.Bounds().y > icon.Bounds().Bottom() && detail.Bounds().y > text.Bounds().Bottom());
    CHECK(Near(icon.Bounds().y, 300 - detail.Bounds().Bottom(), 1));

    // Less and less height: the picture goes first, then the detail. The sentence stays, and nothing overlaps.
    const float words = view.Measure({300, 1000}).h;
    layer.SetBounds({0, 0, 300, words + 20});
    s.scene.Layout();
    CHECK(icon.Bounds().h == 0 && detail.Bounds().h > 0 && detail.Bounds().Bottom() <= words + 20);
    layer.SetBounds({0, 0, 300, words - 4});
    s.scene.Layout();
    CHECK(icon.Bounds().h == 0 && detail.Bounds().h == 0 && text.Bounds().Bottom() <= words - 4);
    view.Set(0xE7F5, L"没有");
    layer.SetBounds({0, 0, 300, 300});
    s.scene.Layout();
    CHECK(view.Text() == L"没有" && icon.Bounds().h > 0 && detail.Bounds().h == 0);
}

TEST(UiNoticeStaysAsLongAsItTakesToRead) {
    const float usual = NoticeCard::Hold({L"Spotify", L"已静音"});
    CHECK(usual == NoticeCard::Hold({L"", L""}));
    CHECK(usual == NoticeCard::Hold({L"网易云音乐", L"已取消静音"}));
    const float device = NoticeCard::Hold({L"扬声器 (Realtek(R) Audio)", L"已设为输出设备，但通话声音仍用原来的设备"});
    CHECK(device > usual + 0.5f);
    const float longest = NoticeCard::Hold({kNames[2], kNames[3]});
    CHECK(longest >= device && longest < 3);
}
