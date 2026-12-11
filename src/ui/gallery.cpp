#include "ui/gallery.h"

#include <windows.h>

#include <shlobj.h>

#include "core/language.h"
#include "core/log.h"
#include "core/tr.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/notice_card.h"
#include "ui/offscreen.h"
#include "ui/panel_frame.h"
#include "ui/picture.h"
#include "ui/scroll.h"

namespace mixbar::ui {

namespace {

// ---- a scene of its own for each specimen, so that each can have the pointer

enum class State { Rest, Hover, Press, Disabled };

struct Specimen {
    Scene scene;
    double time = 1;

    Specimen(Size size, float scale) {
        scene.clock = [this] { return time; };
        scene.Resize(size, scale);
    }

    // Until everything that moves has arrived.
    void Settle() {
        for (int i = 0; i < 200 && (scene.WantsFrame() || i == 0); ++i) {
            time += 0.05;
            scene.RunTimers();
            scene.Frame();
            scene.Layout();
        }
    }
};

// Draws a view as it looks in this state, and returns the room it took.
template <class T>
Size Show(Offscreen& out, Point at, State state, float width, const std::function<std::unique_ptr<T>()>& make,
          const std::function<void(T&)>& after = nullptr) {
    Specimen s({900, 400}, out.GetCanvas().Scale());
    Layer& layer = s.scene.AddLayer();
    std::unique_ptr<T> made = make();
    T& view = *made;
    layer.Root().Insert(0, std::move(made));
    Size size = layer.Measure({width > 0 ? width : kUnbounded, kUnbounded});
    if (width > 0) size.w = width;
    layer.SetBounds({0, 0, size.w, size.h});
    layer.SetOutset(4);
    if (state == State::Disabled) view.SetEnabled(false);
    s.scene.Layout();
    const Point middle{size.w * 0.62f, size.h / 2};
    if (state == State::Hover || state == State::Press) s.scene.PointerMove(middle);
    if (state == State::Press) s.scene.PointerDown(middle);
    if (after) after(view);
    s.Settle();
    out.Draw(s.scene, at);
    return size;
}

void Caption(Offscreen& out, Point at, const wchar_t* text) {
    TextBlock t(text, TextStyle::Caption);
    out.GetCanvas().Text(t, at, 300, theme::kTextFaint);
}

std::vector<Choice> Outputs() {
    return {{Sample(L"Speakers (Realtek High Definition Audio)", L"扬声器 (Realtek High Definition Audio)"), 0xE7F5},
            {Sample(L"Headphones (WH-1000XM5)", L"耳机 (WH-1000XM5)"), 0xE7F6},
            {Sample(L"Display (UHD Monitor)", L"显示器 (UHD Monitor)"), 0xE7F4},
            {L"Focusrite USB Audio", 0xE7F5}};
}

class SampleTile : public Tile {
public:
    SampleTile(Mark mark, bool faint) {
        SetHeight(76);
        SetMark(mark);
        SetFaint(faint);
    }

protected:
    void Paint(Canvas& canvas) override {
        Tile::Paint(canvas);
        canvas.Glyph(0xE7F6, LocalBounds(), 24, Ink());
    }
};

// One that is in use, with everything that can be on it.
class ChosenTile : public Tile {
public:
    ChosenTile() {
        SetHeight(88);
        SetMark(Mark::Chosen);
        auto& all = Add<Column>();
        all.SetPadding(10);
        auto& top = all.Add<Row>();
        top.Add<Icon>(wchar_t(0xE7F6), 24.0f, Ink());
        top.Add<View>().SetGrow(1);
        top.Add<IconButton>(wchar_t(0xED1A)).SetInk(Ink());
        all.Add<Label>(L"WH-1000XM5", TextStyle::Strong).SetColor(Ink());
        all.Add<Label>(Sample(L"Headphones", L"头戴式耳机"), TextStyle::Caption).SetColor(InkDim());
    }
};

std::unique_ptr<Fader> MakeFader(float height) {
    auto f = std::make_unique<Fader>(0.62f);
    f->SetHeight(height);
    return f;
}

std::unique_ptr<IconButton> MakePlayButton() {
    auto b = std::make_unique<IconButton>(wchar_t(0xE768), 24.0f);
    b->SetSize(56, 56);
    b->SetRound(true);
    b->SetFilled(true);
    return b;
}

// As Solo's button is while it is on: a letter in place of the glyph.
std::unique_ptr<IconButton> MakeFilledButton() {
    auto b = std::make_unique<IconButton>();
    b->SetIconText(L"S");
    b->SetFilled(true);
    return b;
}

bool RenderControls(const std::wstring& folder, int dpi) {
    const float scale = dpi / 96.0f;
    Offscreen out({880, 1012}, scale);
    if (!out.Ok()) return false;
    out.Backdrop();
    Canvas& canvas = out.GetCanvas();
    canvas.Body({24, 24, 832, 960}, theme::kRadiusPanel, theme::kBody, theme::kPanelShadow);

    constexpr float kColumns[] = {150, 320, 490, 660};
    constexpr State kStates[] = {State::Rest, State::Hover, State::Press, State::Disabled};
    const wchar_t* const names[] = {Sample(L"Rest", L"平时"), Sample(L"Hover", L"指着"), Sample(L"Press", L"按住"), Sample(L"Disabled", L"停用")};
    for (int i = 0; i < 4; ++i) Caption(out, {kColumns[i], 40}, names[i]);

    float y = 64;
    const auto row = [&](const wchar_t* name, float height, const auto& show) {
        Caption(out, {48, y + (32 - 16) / 2}, name);
        for (int i = 0; i < 4; ++i) show(Point{kColumns[i], y}, kStates[i]);
        y += height;
    };
    row(Sample(L"Button", L"按钮"), 42, [&](Point at, State s) {
        Show<Button>(out, at, s, 0, [] { return std::make_unique<Button>(Tr(Str::OpenFolder)); });
    });
    row(Sample(L"Main button", L"主按钮"), 58, [&](Point at, State s) {
        Show<Button>(out, at, s, 152, [] { return std::make_unique<Button>(Tr(Str::Save), Button::Kind::Main, wchar_t(0xE74E)); });
    });
    row(Sample(L"Icon button", L"图标按钮"), 42, [&](Point at, State s) {
        Show<IconButton>(out, at, s, 0, [] { return std::make_unique<IconButton>(wchar_t(0xE767)); });
        Show<IconButton>(out, {at.x + 40, at.y}, s, 0, [] {
            auto b = std::make_unique<IconButton>(wchar_t(0xE74F));
            b->SetTint(theme::kOff);
            return b;
        });
        Show<IconButton>(out, {at.x + 80, at.y}, s, 0, [] {
            auto b = std::make_unique<IconButton>(wchar_t(0xE7F6));
            b->SetTint(theme::Accent().bright);
            return b;
        });
        Show<IconButton>(out, {at.x + 120, at.y}, s, 0, [] {
            auto b = std::make_unique<IconButton>(wchar_t(0xE711), 10.0f);
            b->SetQuiet(true);
            return b;
        });
    });
    row(Sample(L"Filled, round", L"填充的、圆的"), 68, [&](Point at, State s) {
        Show<IconButton>(out, {at.x, at.y + 12}, s, 0, MakeFilledButton);
        Show<IconButton>(out, {at.x + 44, at.y}, s, 0, MakePlayButton);
        Show<IconButton>(out, {at.x + 108, at.y + 6}, s, 0, [] {
            auto b = std::make_unique<IconButton>(wchar_t(0xE893), 20.0f);
            b->SetSize(44, 44);
            b->SetRound(true);
            return b;
        });
    });
    row(Sample(L"Tile", L"磁贴"), 88, [&](Point at, State s) {
        // The last column has the one that is left out: a tile is never disabled.
        const bool faint = s == State::Disabled;
        Show<SampleTile>(out, at, faint ? State::Rest : s, 72, [&] { return std::make_unique<SampleTile>(Tile::Mark::None, faint); });
        Show<SampleTile>(out, {at.x + 80, at.y}, faint ? State::Rest : s, 72,
                         [&] { return std::make_unique<SampleTile>(faint ? Tile::Mark::Selected : Tile::Mark::Chosen, false); });
    });
    row(Sample(L"Switch", L"开关"), 40, [&](Point at, State s) {
        Show<Toggle>(out, {at.x, at.y + 5}, s, 0, [] { return std::make_unique<Toggle>(false); });
        Show<Toggle>(out, {at.x + 56, at.y + 5}, s, 0, [] { return std::make_unique<Toggle>(true); });
    });
    row(Sample(L"Slider", L"滑块"), 36, [&](Point at, State s) {
        Show<Slider>(out, {at.x, at.y + 2}, s, 148, [] { return std::make_unique<Slider>(0.62f); });
    });
    row(Sample(L"Slider with level", L"带电平的滑块"), 36, [&](Point at, State s) {
        Show<LevelSlider>(out, {at.x, at.y + 2}, s, 148, [] { return std::make_unique<LevelSlider>(0.62f); },
                          [](LevelSlider& l) { l.SetLevel(0.4f); });
    });
    row(Sample(L"Muted, both ends", L"静音、两端"), 42, [&](Point at, State s) {
        if (s == State::Rest)
            Show<LevelSlider>(out, {at.x, at.y + 2}, s, 148, [] {
                auto l = std::make_unique<LevelSlider>(0.62f);
                l->SetMuted(true);
                return l;
            });
        if (s == State::Hover) Show<Slider>(out, {at.x, at.y + 2}, State::Rest, 148, [] { return std::make_unique<Slider>(0.0f); });
        if (s == State::Press) Show<Slider>(out, {at.x, at.y + 2}, State::Rest, 148, [] { return std::make_unique<Slider>(1.0f); });
        if (s == State::Disabled) Show<Slider>(out, {at.x, at.y + 2}, State::Rest, 148, [] { return std::make_unique<Slider>(0.02f); });
    });
    row(Sample(L"Fader", L"推子"), 132, [&](Point at, State s) {
        // With a level, without a meter, and muted.
        Show<Fader>(out, at, s, 0, [] { return MakeFader(120); }, [](Fader& f) { f.SetLevel(0.4f); });
        Show<Fader>(out, {at.x + 48, at.y}, s, 0, [] {
            auto f = MakeFader(120);
            f->SetMetered(false);
            return f;
        });
        Show<Fader>(out, {at.x + 96, at.y}, s, 0, [] {
            auto f = MakeFader(120);
            f->SetMuted(true);
            return f;
        });
    });
    row(Sample(L"Segmented", L"分段选择"), 46, [&](Point at, State s) {
        Show<Segmented>(out, at, s, 152, [] { return std::make_unique<Segmented>(std::vector<Choice>{{Sample(L"Waveform", L"波形")}, {Sample(L"Spectrum", L"频谱")}, {Sample(L"Level", L"电平")}}, 0); });
    });
    row(Sample(L"Drop-down", L"下拉"), 46, [&](Point at, State s) {
        Show<DropDown>(out, at, s == State::Press ? State::Rest : s, 152, [s] {
            auto d = std::make_unique<DropDown>(Outputs(), s == State::Press ? -1 : 1);
            d->SetPlaceholder(Tr(Str::OutputDevice));
            return d;
        });
    });
    row(Sample(L"On a title bar", L"标题栏下拉"), 36, [&](Point at, State s) {
        Show<DropDown>(out, at, s == State::Press ? State::Rest : s, 0, [] {
            auto d = std::make_unique<DropDown>(std::vector<Choice>{{Sample(L"Last 30 s", L"最近 30 秒")}}, 0);
            d->SetCompact(true);
            return d;
        });
    });

    // Text: one line that fits, one cut short, one wrapped; Latin and Chinese side by side.
    const float textY = y + 6;
    Caption(out, {48, textY}, Sample(L"Text", L"文字"));
    const std::wstring longName = L"网易云音乐 - 一个名字特别特别长的播放器窗口标题 (Very Long Window Title)";
    Show<Column>(out, {150, textY}, State::Rest, 220, [&] {
        auto c = std::make_unique<Column>(2.0f);
        c->Add<Label>(L"标题 Title 128%", TextStyle::Title);
        c->Add<Label>(L"重点 Strong 128%", TextStyle::Strong);
        c->Add<Label>(longName);
        c->Add<Label>(L"说明 Caption 48 kHz，24 位，独占模式", TextStyle::Caption);
        auto& w = c->Add<Label>(L"自动换行：" + longName + L"，到这里为止。", TextStyle::Caption);
        w.SetWrap(true);
        return c;
    });
    Show<Label>(out, {390, textY}, State::Rest, 0, [] { return std::make_unique<Label>(L"72%", TextStyle::Value); });
    Show<Row>(out, {390, textY + 44}, State::Rest, 0, [] {
        auto r = std::make_unique<Row>(8.0f);
        for (const wchar_t* g = L"\xE767\xE74F\xE7F5\xE7F6\xE768\xE769"; *g; ++g) r->Add<Icon>(*g, 20.0f);
        return r;
    });

    // The drop-down's list, open over what is below it.
    {
        Specimen s({300, 240}, scale);
        Layer& layer = s.scene.AddLayer();
        auto& d = layer.SetRoot<DropDown>(Outputs(), 1);
        layer.SetBounds({8, 4, 250, 32});
        s.scene.Layout();
        s.scene.PointerDown({120, 20});
        s.scene.PointerUp({120, 20});
        s.scene.PointerMove({120, 100});
        s.Settle();
        if (!d.IsOpen()) return false;
        out.Draw(s.scene, {548, textY - 8});
    }
    return out.Save(folder + Fmt(L"\\controls-%d.png", dpi));
}

// ---- a panel such as those of the overlay

struct Program {
    std::wstring name, path;
    float volume, peak;
    bool muted = false, current = false;
};

class ProgramRow : public ListRow {
public:
    ProgramRow() : ListRow(12) {
        SetPadding({10, 6, 6, 4});
        icon_ = &Add<Picture>();
        icon_->SetSize(28, 28);
        auto& middle = Add<Column>();
        middle.SetGrow(1);
        auto& line = middle.Add<Row>(8.0f);
        name_ = &line.Add<Label>(L"", TextStyle::Body);
        name_->SetGrow(1);
        percent_ = &line.Add<Label>(L"", TextStyle::Caption);
        volume_ = &middle.Add<LevelSlider>();
        volume_->SetHeight(24);
        mute_ = &Add<IconButton>();
        mute_->SetQuiet(true);
    }
    void Bind(const Program& p) {
        icon_->SetProgram(p.path);
        icon_->SetOpacity(p.muted ? 0.45f : 1.0f);
        name_->SetText(p.name);
        name_->SetColor(p.muted ? theme::kTextDim : theme::kText);
        percent_->SetText(Fmt(L"%d%%", static_cast<int>(std::lround(p.volume * 100))));
        volume_->SetValue(p.volume);
        volume_->SetMuted(p.muted);
        volume_->SetLevel(p.peak);
        mute_->SetGlyph(p.muted ? 0xE74F : 0xE995);
        mute_->SetTint(p.muted ? std::optional<Color>(theme::kOff) : std::nullopt);
        SetCurrent(p.current);
    }

private:
    Picture* icon_;
    Label* name_;
    Label* percent_;
    LevelSlider* volume_;
    IconButton* mute_;
};

std::vector<Program> Programs() {
    wchar_t windows[MAX_PATH] = L"C:\\Windows", programs[MAX_PATH] = L"C:\\Program Files (x86)";
    GetWindowsDirectoryW(windows, MAX_PATH);
    ExpandEnvironmentStringsW(L"%ProgramFiles(x86)%", programs, MAX_PATH);
    const std::wstring w = windows, p = programs;
    return {
        {L"Microsoft Edge", p + L"\\Microsoft\\Edge\\Application\\msedge.exe", 0.72f, 0.42f, false, true},
        {L"Windows Media Player", p + L"\\Windows Media Player\\wmplayer.exe", 1.0f, 0.18f},
        {Sample(L"Windows Explorer", L"资源管理器"), w + L"\\explorer.exe", 0.46f, 0.0f, true},
        {Sample(L"A game with a very long name: Ultimate Deluxe Edition of the Year", L"名字很长的一个游戏：终极豪华年度完整版 (Ultimate Edition)"),
         w + L"\\System32\\mmc.exe", 0.88f, 0.75f},
        {Sample(L"An app without an icon", L"没有图标的应用"), w + L"\\no-such-program.exe", 0.30f, 0.06f},
        {Tr(Str::SystemSounds), w + L"\\System32\\control.exe", 0.05f, 0.0f},
    };
}

bool RenderPanel(const std::wstring& folder, int dpi) {
    const float scale = dpi / 96.0f;
    const Size window{460, 500};
    Offscreen out(window, scale);
    if (!out.Ok()) return false;
    out.Backdrop();

    Specimen s(window, scale);
    const std::vector<Program> programs = Programs();
    for (const Program& p : programs) program_icons::Load(p.path, static_cast<int>(std::lround(28 * scale)));

    s.scene.AddLayer().SetFill(Black(0.35f));  // the overlay's dimmed screen
    s.scene.Layers().front()->SetBounds({0, 0, window.w, window.h});
    Layer& layer = s.scene.AddLayer();
    auto& frame = layer.SetRoot<PanelFrame>(Sample(L"Sample", L"示例"));
    auto content = std::make_unique<List>();
    List& list = *content;
    frame.SetContent(std::move(content));
    auto bar = std::make_unique<DropDown>(std::vector<Choice>{{Sample(L"On a title bar", L"标题栏下拉")}}, 0);
    bar->SetCompact(true);
    frame.SetBar(std::move(bar));
    list.Content().SetPadding({8, 0, 8, 8});
    list.Content().SetGap(2);
    const auto refresh = [&] {
        list.Sync<ProgramRow>(programs, [](const Program& p) { return p.name; },
                              [](ProgramRow& r, const Program& p) { r.Bind(p); });
    };
    refresh();
    const Size size = layer.Measure({380, kUnbounded});
    layer.SetBounds({40, 32, 380, size.h});
    s.scene.Layout();
    // The pointer on one row's slider, and one of the many refreshes while it is there.
    const Rect row = list.RowFor(programs[3].name)->WindowBounds();
    s.scene.PointerMove({row.x + 200, row.y + 38});
    refresh();
    s.Settle();
    out.Draw(s.scene, {0, 0});
    return out.Save(folder + Fmt(L"\\panel-%d.png", dpi));
}

// What is in the accent colour, for the accents people choose: the current one first, then Windows' blue, a
// navy and a black that have to be lifted, a yellow that needs dark text, a grey, a green and a pink.
bool RenderAccents(const std::wstring& folder, int dpi) {
    const uint32_t accents[] = {0, 0x0078D4, 0x0B1F5C, 0x000000, 0xFFB900, 0x7A7574, 0x10893E, 0xE3008C};
    constexpr float kRowHeight = 100;
    Offscreen out({980, 40 + 24 + kRowHeight * std::size(accents)}, dpi / 96.0f);
    if (!out.Ok()) return false;
    out.Backdrop();
    out.GetCanvas().Body({20, 16, 940, 24 + kRowHeight * std::size(accents)}, theme::kRadiusPanel, theme::kBody, theme::kPanelShadow);
    float y = 36;
    for (uint32_t accent : accents) {
        if (accent != accents[0] || y > 36) theme::SetAccent(Rgb(accent));
        const float middle = y + 44;  // of a tile
        Show<Button>(out, {40, middle - 24}, State::Rest, 0, [] { return std::make_unique<Button>(Tr(Str::Save), Button::Kind::Main); });
        Show<Button>(out, {108, middle - 24}, State::Hover, 0, [] { return std::make_unique<Button>(Tr(Str::Save), Button::Kind::Main); });
        Show<Toggle>(out, {190, middle - 11}, State::Rest, 0, [] { return std::make_unique<Toggle>(true); });
        Show<Slider>(out, {250, middle - 16}, State::Rest, 130, [] { return std::make_unique<Slider>(0.8f); });
        Show<LevelSlider>(out, {400, middle - 16}, State::Rest, 130, [] { return std::make_unique<LevelSlider>(0.8f); },
                          [](LevelSlider& l) { l.SetLevel(0.4f); });
        Show<Icon>(out, {550, middle - 10}, State::Rest, 0, [] { return std::make_unique<Icon>(wchar_t(0xE7F6), 20.0f, theme::Accent().bright); });
        Show<Fader>(out, {586, y}, State::Rest, 0, [] { return MakeFader(88); }, [](Fader& f) { f.SetLevel(0.4f); });
        Show<IconButton>(out, {642, middle - 16}, State::Rest, 0, MakeFilledButton);
        Show<IconButton>(out, {690, middle - 28}, State::Rest, 0, MakePlayButton);
        Show<ChosenTile>(out, {766, y}, State::Rest, 154, [] { return std::make_unique<ChosenTile>(); });
        y += kRowHeight;
    }
    theme::Refresh();
    return out.Save(folder + Fmt(L"\\accents-%d.png", dpi));
}

bool RenderNotice(const std::wstring& folder, int dpi, const wchar_t* name, const Notice& notice) {
    const float scale = dpi / 96.0f;
    const float room = theme::kNoticeShadow.Extent();
    Specimen s({480, kUnbounded}, scale);
    Layer& layer = s.scene.AddLayer();
    layer.SetOutset(room);
    auto& view = layer.SetRoot<NoticeView>();
    if (!notice.iconPath.empty()) program_icons::Load(notice.iconPath, static_cast<int>(std::lround(NoticeView::kPicture * scale)));
    view.Set(notice);
    const Size size = layer.Measure({640, 100});
    const Size canvas{std::ceil(size.w + 2 * room), std::ceil(size.h + 2 * room)};
    Offscreen out(canvas, scale);
    if (!out.Ok()) return false;
    out.Backdrop();
    layer.SetBounds({room, room - 2, size.w, size.h});
    s.Settle();
    out.Draw(s.scene, {0, 0});
    return out.Save(folder + Fmt(L"\\notice-%ls-%d.png", name, dpi));
}

}  // namespace

bool RenderGallery(const std::wstring& folder, int dpi) {
    wchar_t full[MAX_PATH];
    if (!GetFullPathNameW(folder.c_str(), MAX_PATH, full, nullptr)) return false;
    SHCreateDirectoryExW(nullptr, full, nullptr);
    const std::vector<Program> programs = Programs();
    bool ok = RenderControls(full, dpi);
    ok = RenderPanel(full, dpi) && ok;
    ok = RenderAccents(full, dpi) && ok;
    ok = RenderNotice(full, dpi, L"plain", {programs[0].name, Tr(Str::Unmuted), programs[0].path, 0xE767, Notice::Tone::Plain}) && ok;
    ok = RenderNotice(full, dpi, L"off", {programs[1].name, Tr(Str::Muted), programs[1].path, 0xE74F, Notice::Tone::Off}) && ok;
    ok = RenderNotice(full, dpi, L"quiet", {Tr(Str::NoAppInFront), L"", L"", 0xE992, Notice::Tone::Quiet}) && ok;
    ok = RenderNotice(full, dpi, L"device", {L"WH-1000XM5", L"", L"", 0xE7F6, Notice::Tone::Plain}) && ok;
    ok = RenderNotice(full, dpi, L"failed", {L"Steam Streaming Speakers", Tr(Str::CouldNotSwitch), L"", 0xE7F5, Notice::Tone::Quiet}) && ok;
    ok = RenderNotice(full, dpi, L"player", {Sample(L"Media Player", L"网易云音乐"), Tr(Str::NothingPlaying), L"", 0xE768, Notice::Tone::Quiet}) && ok;
    ok = RenderNotice(full, dpi, L"long",
                      {Sample(L"Focusrite Scarlett 18i20 USB Audio Interface (3rd Generation) with a very long name after it",
                              L"Focusrite Scarlett 18i20 USB Audio Interface (3rd Generation) 以及一个很长的后缀名字"),
                       Tr(Str::NotSwitchedForCommunications), programs[2].path, 0xE7F5, Notice::Tone::Plain}) && ok;
    return ok;
}

}  // namespace mixbar::ui
