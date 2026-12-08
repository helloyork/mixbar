#include "core/ui_thread.h"

#include <windows.h>

#include <mutex>
#include <vector>

namespace mixbar::ui_thread {

namespace {

constexpr wchar_t kClass[] = L"Mixbar.UiThread";
constexpr UINT kMsgRun = WM_APP + 1;

std::mutex g_lock;
std::vector<std::function<void()>> g_queue;
HWND g_window = nullptr;
DWORD g_thread = 0;

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg != kMsgRun) return DefWindowProcW(hwnd, msg, wp, lp);
    std::vector<std::function<void()>> work;
    {
        std::lock_guard<std::mutex> hold(g_lock);
        work.swap(g_queue);
    }
    for (auto& fn : work) fn();
    return 0;
}

}  // namespace

bool Init() {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = Proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    const HWND h = CreateWindowExW(0, kClass, nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    std::lock_guard<std::mutex> hold(g_lock);
    g_window = h;
    g_thread = GetCurrentThreadId();
    return h != nullptr;
}

void Shutdown() {
    HWND h = nullptr;
    std::vector<std::function<void()>> dropped;
    {
        std::lock_guard<std::mutex> hold(g_lock);
        std::swap(h, g_window);
        dropped.swap(g_queue);
    }
    if (h) DestroyWindow(h);
}

void Post(std::function<void()> fn) {
    std::lock_guard<std::mutex> hold(g_lock);
    if (!g_window) return;
    g_queue.push_back(std::move(fn));
    // One message for everything queued until it is handled.
    if (g_queue.size() == 1) PostMessageW(g_window, kMsgRun, 0, 0);
}

bool IsCurrent() {
    return GetCurrentThreadId() == g_thread;
}

}  // namespace mixbar::ui_thread
