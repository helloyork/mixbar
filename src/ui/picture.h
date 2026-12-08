// Pictures: the icon of a program, by the path of its executable, any other picture in memory, and pictures
// that still have to be decoded, such as the cover of a record.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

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
    void SetGlyph(wchar_t glyph);    // the neutral tile with this on it, for what is not a program
    void SetOpacity(float opacity);  // for what is there but silent

protected:
    Size OnMeasure(Size) override { return {24, 24}; }
    void OnLayout() override;
    void Paint(Canvas& canvas) override;
    void OnFrame(double now) override;

private:
    void Ask();

    std::wstring program_;
    std::shared_ptr<const Pixels> pixels_;
    wchar_t glyph_ = 0xE7F4;  // TVMonitor: some program
    bool known_ = false;  // pixels_ is the answer, also when it is null
    int asked_ = 0;       // the size in pixels last asked for
    float opacity_ = 1;
    Transition fade_{1};
    // Goes when the picture does, or when it wants another program: answers on their way then find nobody.
    std::shared_ptr<int> alive_;
};

// A PNG, a JPEG or whatever else Windows can read, as some program handed it over. The middle of it fills a
// square with round corners, as large as SetSize says. It is decoded on the thread pool, at the size it is shown
// in; until that is done the picture before it stays. Where there is none, or it cannot be read, there is a
// neutral tile with a glyph.
class Artwork : public View {
public:
    using Encoded = std::vector<uint8_t>;

    explicit Artwork(wchar_t glyph, float radius = 0) : glyph_(glyph), radius_(radius) {}
    void SetSource(std::shared_ptr<const Encoded> source);  // null for none

    // The middle of the picture, `size` pixels square, or as many as it has. Null when it cannot be read. COM must
    // be initialised.
    static std::shared_ptr<const Pixels> Decode(const Encoded& encoded, int size);

protected:
    Size OnMeasure(Size) override { return {64, 64}; }
    void OnLayout() override { Ask(); }
    void Paint(Canvas& canvas) override;
    void OnFrame(double now) override;

private:
    void Ask();

    const wchar_t glyph_;
    const float radius_;
    std::shared_ptr<const Encoded> source_;
    std::shared_ptr<const Encoded> decoded_;  // what was last read, and at which size
    int decodedSize_ = 0;
    std::shared_ptr<const Pixels> pixels_, before_;
    Transition fade_{1};
    bool busy_ = false;
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);
};

}  // namespace mixbar::ui
