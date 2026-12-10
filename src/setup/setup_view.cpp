#include "setup/setup_view.h"

#include <windows.h>

#include "core/log.h"
#include "ui/canvas.h"

namespace mixbar::setup {

using namespace ui;

namespace {

constexpr wchar_t kClose = 0xE8BB;
constexpr wchar_t kSpeaker = 0xE767;
constexpr float kButton = 28;

// Mixbar's mark, as on its tray icon: a violet rounded square with a speaker.
class Logo : public View {
public:
    static constexpr float kSize = 20;

protected:
    Size OnMeasure(Size) override { return {kSize, kSize}; }
    void Paint(Canvas& canvas) override {
        const Rect r = LocalBounds();
        canvas.Fill(r, r.w * 0.24f, Rgb(0x6D5DFC));
        canvas.GlyphInTheMiddle(kSpeaker, r, r.w * 0.62f, White(1));
    }
};

// What Windows says about an error, without the full stop and the line end; its number when it says nothing.
std::wstring SystemWords(HRESULT hr) {
    wchar_t* text = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                                   static_cast<DWORD>(hr), 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::wstring out = n ? std::wstring(text, n) : std::wstring();
    LocalFree(text);
    while (!out.empty() && (out.back() == L'\r' || out.back() == L'\n' || out.back() == L'.' || out.back() == L'\x3002' || out.back() == L' '))
        out.pop_back();
    if (out.empty()) out = Fmt(L"0x%08X", static_cast<unsigned>(hr));
    return out;
}

}  // namespace

std::wstring Problem(const SetupState& s) {
    using Step = Outcome::Step;
    const bool u = s.uninstall;
    std::wstring what;
    switch (s.outcome.failed) {
    case Step::None: break;
    case Step::EndMixbar: what = L"Mixbar 未能退出"; break;
    case Step::Folder: what = L"无法创建安装文件夹"; break;
    case Step::Files: what = L"无法写入安装文件夹"; break;
    case Step::Task: what = u ? L"无法删除计划任务" : L"无法创建计划任务"; break;
    case Step::Shortcut: what = u ? L"无法删除开始菜单项" : L"无法创建开始菜单项"; break;
    case Step::Entry: what = u ? L"无法从应用列表中删除" : L"无法添加到应用列表"; break;
    case Step::Remove: what = L"无法删除安装文件夹"; break;
    case Step::UserData: what = L"无法删除设置和布局"; break;
    case Step::Other: break;
    }
    std::wstring line = u ? L"卸载失败" : L"安装失败";
    if (!what.empty()) line += L"\x3000" + what;
    if (FAILED(s.outcome.error) && s.outcome.error != E_FAIL) line += (what.empty() ? L"\x3000" : L"：") + SystemWords(s.outcome.error);
    return line;
}

SetupCard::SetupCard() : Card(theme::kBody, theme::kRadiusPanel, Shadow{10, 4, 0.5f}) {
    auto& bar = Add<Row>(0.0f);
    bar.SetPadding({16, 0, 6, 0});
    bar.SetHeight(kTitleHeight);
    bar.Add<Logo>().SetMargin({0, 0, 10, 0});
    title_ = &bar.Add<Label>(L"Mixbar", TextStyle::Strong);
    auto& version = bar.Add<Label>(L"", TextStyle::Caption);
    version.SetMargin({8, 0, 0, 0});
    version.SetGrow(1);
    version_ = &version;
    close_ = &bar.Add<IconButton>(kClose, 10.0f);
    close_->SetSize(kButton, kButton);
    close_->SetQuiet(true);
    close_->SetTip(L"关闭");
    close_->onClick = [this] { Call(onClose); };

    auto& body = Add<Column>(12.0f);
    body.SetPadding({theme::kPadding, 4, theme::kPadding, theme::kPadding});
    detail_ = &body.Add<Label>(L"", TextStyle::Caption);
    auto& row = body.Add<Row>(theme::kGap);
    row.SetHeight(theme::kControlHeight);
    choiceRow_ = &row;
    choiceLabel_ = &row.Add<Label>(L"", TextStyle::Body);
    choiceLabel_->SetGrow(1);
    toggle_ = &row.Add<Toggle>(true);
    toggle_->onChange = [this](bool on) { Call(onChoice, on); };
    main_ = &body.Add<Button>(L"", Button::Kind::Main);
    main_->onClick = [this] { Call(onMain); };
    status_ = &body.Add<Label>(L"", TextStyle::Caption);
    status_->SetWrap(true, 2);
    SetWidth(kWidth);
}

void SetupCard::Set(const SetupState& s) {
    const bool working = s.phase == Phase::Working, done = s.phase == Phase::Done;
    const bool same = s.installed && *s.installed == s.version;
    version_->SetText(s.version);

    detail_->SetText(!s.uninstall && s.installed ? (same ? std::wstring(L"已安装") : L"已安装 " + *s.installed) : std::wstring());
    detail_->SetVisible(!done && !detail_->Text().empty());

    choiceLabel_->SetText(s.uninstall ? L"同时删除设置和布局" : L"登录时启动");
    toggle_->SetOn(s.choice);
    choiceRow_->SetVisible(!done);
    choiceRow_->SetEnabled(!working);

    std::wstring main;
    if (s.uninstall) main = working ? L"正在卸载" : done ? L"完成" : L"卸载";
    else if (working) main = L"正在安装";
    else if (done) main = s.restarted ? L"完成" : L"启动 Mixbar";
    else main = !s.installed ? L"安装" : same ? L"重新安装" : L"更新";
    main_->SetText(main);
    main_->SetEnabled(!working);
    main_->SetTip(done ? std::wstring() : s.folder);

    std::wstring status;
    Color color = theme::kTextDim;
    switch (s.phase) {
    case Phase::Done: status = s.uninstall ? L"已卸载" : s.installed && !same ? L"已更新" : L"已安装"; break;
    case Phase::Declined: status = L"需要管理员权限", color = theme::kOff; break;
    case Phase::Failed: status = Problem(s), color = theme::kOff; break;
    case Phase::Ready:
    case Phase::Working: break;
    }
    status_->SetText(status);
    status_->SetColor(color);
    status_->SetTipWhenTrimmed(true);
    status_->SetVisible(!status.empty());
    status_->SetTextAlign(done ? TextAlign::Center : TextAlign::Near);

    close_->SetEnabled(!working);
}

bool SetupCard::CaptionAt(Point p) const {
    const Rect card = WindowBounds();
    return Rect{card.x, card.y, card.w, kTitleHeight}.Contains(p) && !close_->WindowBounds().Contains(p);
}

}  // namespace mixbar::setup
