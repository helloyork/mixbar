// Brings work to the UI thread.
//
// Core Audio and WinRT report from threads of their own. Their callbacks do nothing but hand what
// they were told to Post; windows, stores and features are only ever touched on the UI thread, so
// none of them needs a lock.
#pragma once

#include <functional>

namespace mixbar::ui_thread {

// Call once on the thread that runs the message loop, before anything can post to it.
bool Init();
void Shutdown();  // work still queued is dropped

// Runs `fn` on the UI thread, in the order posted. From any thread; never blocks. An object that
// posts work about itself must outlive it or pass something that tells whether it still lives (a
// weak_ptr): the work runs after the poster has returned.
void Post(std::function<void()> fn);

bool IsCurrent();

}  // namespace mixbar::ui_thread
