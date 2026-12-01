#include "app/tray.h"

#include <d2d1.h>
#include <dwrite.h>
#include <shellapi.h>
#include <wrl/client.h>

#include <algorithm>

namespace mixbar {

using Microsoft::WRL::ComPtr;

namespace {

// A violet rounded square with a white speaker glyph, drawn at the tray's own size so it is crisp
// at any scale. No .ico file to keep in step.
HICON MakeIcon() {
    const int n = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = n;
    bi.bmiHeader.biHeight = -n;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP color = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!color) {
        DeleteDC(dc);
        return nullptr;
    }
    HGDIOBJ old = SelectObject(dc, color);

    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dw;
    ComPtr<ID2D1DCRenderTarget> rt;
    const auto props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    RECT rc{0, 0, n, n};
    if (SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf())) &&
        SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                      reinterpret_cast<IUnknown**>(dw.GetAddressOf()))) &&
        SUCCEEDED(d2d->CreateDCRenderTarget(&props, &rt)) && SUCCEEDED(rt->BindDC(dc, &rc))) {
        rt->BeginDraw();
        rt->Clear(D2D1::ColorF(0, 0, 0, 0));
        ComPtr<ID2D1SolidColorBrush> brush;
        rt->CreateSolidColorBrush(D2D1::ColorF(0x6D5DFC), &brush);
        const float f = static_cast<float>(n);
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, f - 0.5f, f - 0.5f), f * 0.24f, f * 0.24f),
                                 brush.Get());
        ComPtr<IDWriteTextFormat> tf;
        // Segoe MDL2 Assets has the glyph on Windows 10 and 11 alike.
        dw->CreateTextFormat(L"Segoe MDL2 Assets", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                             DWRITE_FONT_STRETCH_NORMAL, f * 0.62f, L"", &tf);
        if (tf) {
            tf->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            tf->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            brush->SetColor(D2D1::ColorF(1, 1, 1, 1));
            rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            const wchar_t glyph = 0xE767;  // Volume
            rt->DrawTextW(&glyph, 1, tf.Get(), D2D1::RectF(0, 0, f, f), brush.Get());
        }
        rt->EndDraw();
    }
    GdiFlush();
    // Icons want straight alpha; Direct2D drew premultiplied.
    auto* px = static_cast<BYTE*>(bits);
    for (int i = 0; i < n * n; ++i, px += 4)
        if (px[3] && px[3] < 255)
            for (int c = 0; c < 3; ++c) px[c] = static_cast<BYTE>(std::min(255, px[c] * 255 / px[3]));
    SelectObject(dc, old);
    DeleteDC(dc);
    HBITMAP mask = CreateBitmap(n, n, 1, 1, nullptr);
    ICONINFO ii{TRUE, 0, 0, mask, color};
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(mask);
    DeleteObject(color);
    return icon;
}

NOTIFYICONDATAW Data(HWND owner) {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = owner;
    nid.uID = 1;
    return nid;
}

}  // namespace

UINT Tray::TaskbarCreatedMessage() {
    static const UINT msg = RegisterWindowMessageW(L"TaskbarCreated");
    return msg;
}

bool Tray::Add(HWND owner, const std::wstring& tip) {
    owner_ = owner;
    tip_ = tip;
    if (!icon_) icon_ = MakeIcon();
    NOTIFYICONDATAW nid = Data(owner_);
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = kCallback;
    nid.hIcon = icon_;
    wcsncpy_s(nid.szTip, tip_.c_str(), _TRUNCATE);
    if (!Shell_NotifyIconW(NIM_ADD, &nid)) return false;
    nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nid);
    return true;
}

void Tray::Restore() {
    if (owner_) Add(owner_, tip_);
}

void Tray::Remove() {
    if (!owner_) return;
    NOTIFYICONDATAW nid = Data(owner_);
    Shell_NotifyIconW(NIM_DELETE, &nid);
    if (icon_) DestroyIcon(icon_);
    icon_ = nullptr;
    owner_ = nullptr;
}

UINT Tray::ShowMenu(POINT at) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, L"Mixbar");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kExit, L"退出");
    // The menu only dismisses on an outside click if its owner is in front.
    SetForegroundWindow(owner_);
    const UINT cmd = static_cast<UINT>(
        TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, at.x, at.y, 0, owner_, nullptr));
    PostMessageW(owner_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    return cmd;
}

}  // namespace mixbar
