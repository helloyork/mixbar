#include "setup/setup_view.h"

#include <windows.h>

#include "core/log.h"
#include "core/tr.h"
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

// What Windows says about an error, without the full stop and the line end; its number when it says nothing. In the language
// of the moment where Windows has it, else in Windows' own.
std::wstring SystemWords(HRESULT hr) {
    const auto ask = [hr](DWORD language) {
        wchar_t* text = nullptr;
        const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                                       static_cast<DWORD>(hr), language, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
        std::wstring out = n ? std::wstring(text, n) : std::wstring();
        LocalFree(text);
        return out;
    };
    std::wstring out = ask(CurrentLanguage() == Language::Chinese ? MAKELANGID(LANG_CHINESE_SIMPLIFIED, SUBLANG_CHINESE_SIMPLIFIED)
                                                                   : MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US));
    if (out.empty()) out = ask(0);
    while (!out.empty() && (out.back() == L'\r' || out.back() == L'\n' || out.back() == L'.' || out.back() == L'\x3002' || out.back() == L' '))
        out.pop_back();
    if (out.empty()) out = Fmt(L"0x%08X", static_cast<unsigned>(hr));
    return out;
}

}  // namespace

std::wstring Problem(const SetupState& s) {
    using Step = Outcome::Step;
    const bool u = s.uninstall;
    std::optional<Str> what;
    switch (s.outcome.failed) {
    case Step::None: break;
    case Step::EndMixbar: what = Str::CouldNotCloseMixbar; break;
    case Step::Folder: what = Str::CouldNotCreateInstallFolder; break;
    case Step::Files: what = Str::CouldNotWriteInstallFolder; break;
    case Step::Task: what = u ? Str::CouldNotRemoveTask : Str::CouldNotCreateTask; break;
    case Step::Shortcut: what = u ? Str::CouldNotRemoveShortcut : Str::CouldNotCreateShortcut; break;
    case Step::Entry: what = u ? Str::CouldNotRemoveFromApps : Str::CouldNotAddToApps; break;
    case Step::Remove: what = Str::CouldNotRemoveInstallFolder; break;
    case Step::UserData: what = Str::CouldNotRemoveSettings; break;
    case Step::Other: break;
    }
    const std::wstring& failed = Tr(u ? Str::CouldNotUninstall : Str::CouldNotInstall);
    const bool because = FAILED(s.outcome.error) && s.outcome.error != E_FAIL;
    if (what && because) return Tr(Str::ProblemAtBecause, failed, Tr(*what), SystemWords(s.outcome.error));
    if (what) return Tr(Str::ProblemAt, failed, Tr(*what));
    if (because) return Tr(Str::ProblemBecause, failed, SystemWords(s.outcome.error));
    return failed;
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
    close_->SetTip(Tr(Str::Close));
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

    detail_->SetText(!s.uninstall && s.installed ? (same ? Tr(Str::Installed) : Tr(Str::InstalledVersion, *s.installed)) : std::wstring());
    detail_->SetVisible(!done && !detail_->Text().empty());

    choiceLabel_->SetText(Tr(s.uninstall ? Str::AlsoRemoveSettings : Str::StartAtSignIn));
    toggle_->SetOn(s.choice);
    choiceRow_->SetVisible(!done);
    choiceRow_->SetEnabled(!working);

    Str main;
    if (s.uninstall) main = working ? Str::Uninstalling : done ? Str::Done : Str::Uninstall;
    else if (working) main = Str::Installing;
    else if (done) main = s.restarted ? Str::Done : Str::StartMixbar;
    else main = !s.installed ? Str::Install : same ? Str::Reinstall : Str::Update;
    main_->SetText(Tr(main));
    main_->SetEnabled(!working);
    main_->SetTip(done ? std::wstring() : s.folder);

    std::wstring status;
    Color color = theme::kTextDim;
    switch (s.phase) {
    case Phase::Done: status = Tr(s.uninstall ? Str::Uninstalled : s.installed && !same ? Str::Updated : Str::Installed); break;
    case Phase::Declined: status = Tr(Str::AdministratorPermissionRequired), color = theme::kOff; break;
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
