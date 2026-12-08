// Pictures: the icon of a program, by the path of its executable, and any other picture in memory.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "ui/motion.h"
#include "ui/pixels.h"
#include "ui/view.h"

namespace mixbar::ui {

// The icons of programs. Reading one opens the program's file, which can take long (a sleeping disk, a
// network share), so it happens on the system's thread pool, once for each program and size.
namespace program_icons {

// The icon at this size in pixels, or the nearest larger one the program has made smaller. With an
// answer already there, returns true and puts it in `icon`: null for a program without an icon.
// Otherwise returns false and calls `ready` with it on the UI thread later. UI thread only.
using Ready = std::function<void(std::shared_ptr<const Pixels>)>;
bool Get(const std::wstring& path, int size, std::shared_ptr<const Pixels>* icon, Ready ready);

// Reads it now, on this thread, and keeps it for Get. For previews, where nobody waits.
std::shared_ptr<const Pixels> Load(const std::wstring& path, int size);

}  // namespace program_icons

// Square, and as large as SetSize says. A program's icon fades in when it has to be read first; until
// then there is nothing, and a program without one gets a neutral tile.
class Picture : public View {
public:
    Picture() = default;
    explicit Picture(std::wstring program) : program_(std::move(program)) {}

    void SetProgram(std::wstring path);
    void SetImage(std::shared_ptr<const Pixels> pixels);  // instead of a program's icon
    void SetOpacity(float opacity);                       // for what is there but silent

protected:
    Size OnMeasure(Size) override { return {24, 24}; }
    void OnLayout() override;
    void Paint(Canvas& canvas) override;
    void OnFrame(double now) override;

private:
    void Ask();

    std::wstring program_;
    std::shared_ptr<const Pixels> pixels_;
    bool known_ = false;  // pixels_ is the answer, also when it is null
    int asked_ = 0;       // the size in pixels last asked for
    float opacity_ = 1;
    Transition fade_{1};
    // Goes when the picture does, or when it wants another program: answers on their way then find nobody.
    std::shared_ptr<int> alive_;
};

}  // namespace mixbar::ui
