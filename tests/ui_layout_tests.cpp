// These measure real text with DirectWrite, which needs no desktop. They compare texts with each other,
// not with numbers: fonts differ from one Windows to the next.
#include <algorithm>

#include "check.h"
#include "ui/controls.h"
#include "ui/notice_card.h"
#include "ui/scroll.h"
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

// In one line, at any width: nothing on anything else, and what does not fit is cut short, the title first.
TEST(UiNoticeCardFitsWhatItSays) {
    const auto fits = [](float scale, float most, const Notice& notice) {
        Stage s(scale, {640, 120});
        Layer& layer = s.Add({0, 0, 10, 10});
        auto& view = layer.SetRoot<NoticeView>();
        view.Set(notice);
        const Size size = layer.Measure({most, 100});
        CHECK(size.w <= std::min(most, 480.0f) && size.h == 48);
        layer.SetBounds({0, 0, size.w, size.h});
        s.scene.Layout();
        const View& row = *view.Children()[0];
        CHECK(row.Children()[0]->Visible() == !notice.iconPath.empty() && row.Children()[1]->Visible() == notice.iconPath.empty());
        float end = 0;
        for (auto& c : row.Children()) {
            if (!c->Visible()) continue;
            CHECK(c->Bounds().x >= end + 12 - 1 / scale && c->Bounds().Right() <= size.w - 18 + 1 / scale);  // edges are on pixels
            CHECK(Near(c->Bounds().Center().y, 24, 1));
            end = c->Bounds().Right();
        }
        const View& words = *row.Children()[2];
        const View &title = *words.Children()[0], &text = *words.Children()[1];
        const float room = words.GetSize().w, whole = words.Children()[0]->Measure({kUnbounded, 48}).w, rest = words.Children()[1]->Measure({kUnbounded, 48}).w;
        CHECK(text.Visible() == !notice.text.empty() && title.Bounds().x == 0 && title.Bounds().Right() <= room + 0.5f);
        CHECK(title.GetSize().w >= std::min(whole, room / 2) - 0.5f);
        if (!text.Visible()) return;
        CHECK(text.Bounds().x >= title.Bounds().Right() + 9.5f && text.Bounds().Right() <= room + 0.5f);
        // The title gives way to the text as long as it keeps its half.
        if (title.GetSize().w > room / 2 + 0.5f) CHECK(text.GetSize().w >= rest - 0.5f);
        // Where both fit, neither is cut. (Rounding to pixels may take less than one, which a text does not mind.)
        if (whole + 10 + rest <= room) CHECK(title.GetSize().w > whole - 1 && text.GetSize().w > rest - 1);
    };
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f})
        for (const float most : {640.0f, 480.0f, 300.0f, 160.0f})
            for (const std::wstring& title : kNames)
                for (const std::wstring& text : {std::wstring(L"已静音"), std::wstring(L"已取消静音"), kNames[3], std::wstring()})
                    for (const wchar_t* icon : {L"C:\\no-such-program.exe", L""})
                        fits(scale, most, {title, text, icon, 0xE74F, Notice::Tone::Off});
}

// Without a program's picture, a letter stands where the glyph would (Solo's S for the system sounds).
TEST(UiNoticeCardShowsALetterInPlaceOfTheGlyph) {
    Stage s(1.5f, {640, 120});
    Layer& layer = s.Add({0, 0, 400, 48});
    auto& view = layer.SetRoot<NoticeView>();
    const View& row = *view.Children()[0];
    view.Set({L"系统声音", L"Solo", L"", 0, Notice::Tone::Plain, nullptr, L"S"});
    s.scene.Layout();
    CHECK(!row.Children()[0]->Visible() && row.Children()[1]->Visible());
    view.Set({L"系统声音", L"Solo", L"C:\\no-such-program.exe", 0, Notice::Tone::Plain, nullptr, L"S"});
    CHECK(row.Children()[0]->Visible() && !row.Children()[1]->Visible());  // the picture wins, as over a glyph
    view.Set({L"无前台应用", L"", L"", 0, Notice::Tone::Quiet});
    CHECK(!row.Children()[0]->Visible() && !row.Children()[1]->Visible());  // neither a glyph nor a letter
}

TEST(UiPlaceholderIsInTheMiddle) {
    Stage s(1, {400, 400});
    Layer& layer = s.Add({0, 0, 300, 300});
    auto& view = layer.SetRoot<Placeholder>(L"无输出设备");
    s.scene.Layout();
    const View& text = *view.Children()[0];
    CHECK(Near(text.Bounds().y, 300 - text.Bounds().Bottom(), 1) && text.Bounds().x == 300 - text.Bounds().Right());
    // Where it has no room in one line it takes more, and stays in the middle.
    const float line = text.Bounds().h;
    view.Set(kNames[2]);
    layer.SetBounds({0, 0, 120, 300});
    s.scene.Layout();
    CHECK(view.Text() == kNames[2] && text.Bounds().h > line && Near(text.Bounds().y, 300 - text.Bounds().Bottom(), 1));
}

TEST(UiAGridSharesItsWidthAndLeavesNoHoles) {
    Stage s(1.5f, {600, 400});
    Layer& layer = s.Add({0, 0, 400, 300});
    auto& grid = layer.SetRoot<Grid>(120.0f, 60.0f, 8.0f);
    std::vector<View*> cells;
    for (int i = 0; i < 7; ++i) cells.push_back(&grid.Add<Probe>());
    s.scene.Layout();
    CHECK(grid.Columns(400) == 3 && grid.Columns(375) == 2 && grid.Columns(376) == 3 && grid.Columns(50) == 1);
    for (int i = 0; i < 7; ++i) {
        const Rect r = cells[i]->Bounds();
        CHECK(r.h == 60 && r.y == i / 3 * 68.0f && r.w >= 120 && OnPixel(r.x, 1.5f) && OnPixel(r.Right(), 1.5f));
        if (i % 3 == 0) CHECK(r.x == 0);
        else CHECK(Near(r.x - cells[i - 1]->Bounds().Right(), 8, 0.7f));
        if (i % 3 == 2) CHECK(Near(r.Right(), 400, 0.7f));
    }
    CHECK(grid.Measure({400, kUnbounded}).h == 3 * 68 - 8);
    cells[1]->SetVisible(false);
    s.scene.Layout();
    CHECK(Near(cells[2]->Bounds().x, 136, 1) && cells[2]->Bounds().y == 0);
    CHECK(cells[3]->Bounds().y == 0 && cells[4]->Bounds().x == 0 && cells[4]->Bounds().y == 68);
    CHECK(grid.Measure({400, kUnbounded}).h == 2 * 68 - 8);
    for (View* c : cells) c->SetVisible(false);
    CHECK(grid.Measure({400, kUnbounded}).h == 0);
}

// What is in it besides the items stays behind them, whatever comes and goes.
TEST(UiATileListKeepsWhatIsBehindItsTiles) {
    Stage s(1, {400, 400});
    auto& list = s.Add({0, 0, 400, 300}).SetRoot<TileList>(120.0f, 60.0f);
    View& last = list.Tiles().Add<Probe>();
    const auto sync = [&](std::vector<std::wstring> keys) {
        list.Sync<Probe>(keys, [](const std::wstring& k) { return k; }, [](Probe&, const std::wstring&) {});
        s.scene.Layout();
    };
    sync({L"a", L"b"});
    View* b = list.RowFor(L"b");
    CHECK(list.Count() == 2 && list.Tiles().Children().back().get() == &last && last.Bounds().x > b->Bounds().x);
    sync({L"b", L"c", L"d", L"e"});
    CHECK(list.RowFor(L"b") == b && b->Bounds().x == 0 && list.Tiles().Children().back().get() == &last);
    CHECK(last.Bounds().y == 68);
    sync({});
    CHECK(list.Count() == 0 && list.Tiles().Children().size() == 1 && last.Bounds().x == 0 && last.Bounds().y == 0);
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
