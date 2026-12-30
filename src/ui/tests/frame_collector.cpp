#include "frame_collector.hpp"

#include <d3d11_1.h>
#include <wrl/client.h>

#include <cstring>

using Microsoft::WRL::ComPtr;

namespace msix::uitest {

struct FrameCollector::Impl {
    mutable std::mutex m;
    std::map<ui::ViewId, Image> images;
    std::map<ui::ViewId, Popup> popups;
    std::uint64_t total = 0;
    ComPtr<ID3D11Device1> device;
    ComPtr<ID3D11DeviceContext> context;
};

FrameCollector::FrameCollector() : impl_(new Impl) {
    ComPtr<ID3D11Device> dev;
    if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr,
                                    0, D3D11_SDK_VERSION, &dev, nullptr, &impl_->context)))
        dev.As(&impl_->device);
}

FrameCollector::~FrameCollector() { delete impl_; }

void FrameCollector::on_frame(const ui::Frame& f) {
    std::lock_guard lock(impl_->m);
    ++impl_->total;
    const bool popup = f.layer == ui::FrameLayer::popup;
    if (popup && f.width <= 0) {
        impl_->popups[f.view].visible = false; // the popup closed
        return;
    }
    Image& img = popup ? impl_->popups[f.view].image : impl_->images[f.view];
    ++img.frames;
    bool rgba = f.format == ui::FrameFormat::rgba8_premultiplied;
    if (f.shared_texture && impl_->device) {
        ComPtr<ID3D11Texture2D> shared;
        if (FAILED(impl_->device->OpenSharedResource1(static_cast<HANDLE>(f.shared_texture), IID_PPV_ARGS(&shared)))) return;
        D3D11_TEXTURE2D_DESC td{};
        shared->GetDesc(&td);
        rgba = td.Format == DXGI_FORMAT_R8G8B8A8_UNORM;
        td.BindFlags = 0;
        td.MiscFlags = 0;
        td.Usage = D3D11_USAGE_STAGING;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED(impl_->device->CreateTexture2D(&td, nullptr, &staging))) return;
        impl_->context->CopyResource(staging.Get(), shared.Get());
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(impl_->context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m))) return;
        img.width = static_cast<int>(td.Width);
        img.height = static_cast<int>(td.Height);
        img.bgra.resize(static_cast<std::size_t>(img.width) * img.height);
        for (int y = 0; y < img.height; ++y)
            std::memcpy(&img.bgra[static_cast<std::size_t>(y) * img.width], static_cast<const char*>(m.pData) + y * m.RowPitch,
                        static_cast<std::size_t>(img.width) * 4);
        impl_->context->Unmap(staging.Get(), 0);
        img.shared_texture = true;
    } else if (f.pixels) {
        img.width = f.width;
        img.height = f.height;
        img.bgra.resize(static_cast<std::size_t>(f.width) * f.height);
        for (int y = 0; y < f.height; ++y)
            std::memcpy(&img.bgra[static_cast<std::size_t>(y) * f.width],
                        static_cast<const char*>(f.pixels) + static_cast<std::size_t>(y) * f.stride,
                        static_cast<std::size_t>(f.width) * 4);
        img.shared_texture = false;
    } else {
        return;
    }
    if (rgba) // keep one layout for tests: swap R and B
        for (auto& p : img.bgra) p = (p & 0xFF00FF00u) | ((p & 0x00FF0000u) >> 16) | ((p & 0x000000FFu) << 16);
    if (popup) {
        impl_->popups[f.view].rect = f.popup_rect;
        impl_->popups[f.view].visible = true;
    }
}

FrameCollector::Popup FrameCollector::popup(ui::ViewId view) const {
    std::lock_guard lock(impl_->m);
    const auto it = impl_->popups.find(view);
    return it == impl_->popups.end() ? Popup{} : it->second;
}

FrameCollector::Image FrameCollector::latest(ui::ViewId view) const {
    std::lock_guard lock(impl_->m);
    const auto it = impl_->images.find(view);
    return it == impl_->images.end() ? Image{} : it->second;
}

std::uint64_t FrameCollector::total_frames() const {
    std::lock_guard lock(impl_->m);
    return impl_->total;
}

} // namespace msix::uitest
