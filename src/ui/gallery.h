// mixbar.exe --render-ui: the controls, a sample panel and the notice card as PNGs, painted by the code
// that paints the windows. Open these after changing anything in theme.h.
#pragma once

#include <string>

namespace mixbar::ui {

// Writes controls-<dpi>.png (every control in every state), panel-<dpi>.png, accents-<dpi>.png (other
// accent colours than the system's) and notice-<which>-<dpi>.png into the folder, which is created. False
// when something could not be written; the log says what.
bool RenderGallery(const std::wstring& folder, int dpi);

}  // namespace mixbar::ui
