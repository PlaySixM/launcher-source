// Minimal Direct3D 11 renderer for the off-screen demo: draws an animated "game" scene
// and composites UI frames delivered by msix_ui (RenderMode::offscreen_frames) on top,
// with premultiplied-alpha blending. It is the stand-in for a game's own renderer.
#pragma once

#include "msix/ui/host.hpp"

#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace demo {

class Renderer final : public msix::ui::FrameSink {
public:
    /// Creates the device (default adapter, like CEF's GPU process) and a flip-model swap chain.
    bool init(HWND hwnd, std::string& error);
    void resize(UINT width, UINT height);

    /// FrameSink: copies the frame into this renderer's own texture for the view. The
    /// shared texture is only valid during the call (CEF reuses it), so it is copied here.
    void on_frame(const msix::ui::Frame& frame) override;

    /// Draws the scene, then the views in the given order (bottom to top), then presents.
    void render(double time_seconds, const std::vector<msix::ui::ViewInfo>& bottom_to_top);
    void forget(msix::ui::ViewId view);

    ID3D11Device* device() const { return device_.Get(); }
    /// LUID of the adapter in use (the browser must render on the same adapter).
    LUID adapter_luid() const { return luid_; }

    // Statistics for the measurement tool.
    std::uint64_t frames_received() const { return frames_received_; }
    std::uint64_t shared_frames() const { return shared_frames_; }
    double last_copy_ms() const { return last_copy_ms_; }

    /// Samples one pixel of the next rendered image, before it is presented (flip-model
    /// back buffers are undefined after Present). Result as 0xAARRGGBB in last_sample().
    void request_sample(int x, int y) { sample_x_ = x; sample_y_ = y; sample_pending_ = true; }
    bool sample_ready() const { return !sample_pending_ && sample_valid_; }
    std::uint32_t last_sample() const { return sample_; }

private:
    struct ViewTexture {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
        int width = 0;
        int height = 0;
        DXGI_FORMAT format = DXGI_FORMAT_B8G8R8A8_UNORM;
        bool valid = false;
    };
    /// One view's latest frame, plus its popup layer (an open <select> list) drawn above it.
    struct ViewLayers {
        ViewTexture view;
        ViewTexture popup;
        msix::ui::Rect popup_rect;
        bool popup_visible = false;
    };
    bool ensure_texture(ViewTexture& t, int width, int height, DXGI_FORMAT format);
    bool create_targets();

    Microsoft::WRL::ComPtr<ID3D11Device1> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_chain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> back_buffer_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps_scene_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps_quad_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constants_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> blend_premultiplied_;
    std::map<msix::ui::ViewId, ViewLayers> views_;
    UINT width_ = 0;
    UINT height_ = 0;
    LUID luid_{};
    std::uint64_t frames_received_ = 0;
    std::uint64_t shared_frames_ = 0;
    double last_copy_ms_ = 0;
    bool read_pixel(int x, int y, std::uint32_t& argb);
    int sample_x_ = 0, sample_y_ = 0;
    bool sample_pending_ = false, sample_valid_ = false;
    std::uint32_t sample_ = 0;
};

} // namespace demo
