// FrameSink for tests of RenderMode::offscreen_frames: keeps the latest frame of each view
// as CPU pixels (copying shared D3D11 textures through a staging texture), so tests can
// composite and sample them exactly like a game renderer would display them.
#pragma once

#include "msix/ui/host.hpp"

#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

namespace msix::uitest {

class FrameCollector final : public ui::FrameSink {
public:
    FrameCollector();
    ~FrameCollector() override;
    void on_frame(const ui::Frame& frame) override;

    struct Image {
        int width = 0;
        int height = 0;
        std::vector<std::uint32_t> bgra; // premultiplied
        std::uint64_t frames = 0;
        bool shared_texture = false;
    };
    /// Copy of the latest image of a view (empty if none yet).
    Image latest(ui::ViewId view) const;
    std::uint64_t total_frames() const;

    /// The popup layer (an open <select> list) of a view, at `rect` within the view.
    struct Popup {
        Image image;
        ui::Rect rect;
        bool visible = false;
    };
    Popup popup(ui::ViewId view) const;

private:
    struct Impl;
    Impl* impl_;
};

} // namespace msix::uitest
