#include "renderer.hpp"

#include <d3dcompiler.h>

#include <chrono>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace demo {

namespace {

const char* kShaders = R"HLSL(
cbuffer C : register(b0) { float4 rect; float2 screen; float time; float pad; };
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
V vs(uint id : SV_VertexID) {
    V o;
    float2 uv = float2(id & 1, id >> 1);
    float2 px = rect.xy + uv * rect.zw;
    o.pos = float4(px.x / screen.x * 2 - 1, 1 - px.y / screen.y * 2, 0, 1);
    o.uv = uv;
    return o;
}
Texture2D tex : register(t0);
SamplerState smp : register(s0);
float4 ps_quad(V i) : SV_Target { return tex.Sample(smp, i.uv); }   // premultiplied BGRA
float4 ps_scene(V i) : SV_Target {
    float2 p = i.uv;
    float horizon = 0.55;
    float3 sky = lerp(float3(0.12, 0.23, 0.43), float3(0.35, 0.55, 0.9), p.y / horizon);
    float3 ground = float3(0.19, 0.22, 0.2);
    float3 c = p.y < horizon ? sky : ground;
    // skyline
    float bx = frac(p.x * 7.0);
    float bh = 0.12 + 0.18 * frac(sin(floor(p.x * 7.0) * 12.9898) * 43758.5453);
    if (p.y < horizon && p.y > horizon - bh && bx > 0.15 && bx < 0.85) c = float3(0.13, 0.13, 0.2);
    // lane markings scrolling with time
    if (abs(p.y - 0.78) < 0.006 && frac(p.x * 12.0 - time * 1.5) < 0.5) c = float3(0.86, 0.78, 0.35);
    // a moving car
    float cx = 0.5 + 0.38 * sin(time * 0.6);
    if (abs(p.x - cx) < 0.06 && abs(p.y - 0.86) < 0.025) c = float3(0.78, 0.16, 0.2);
    return float4(c, 1);
}
)HLSL";

struct Constants {
    float rect[4];
    float screen[2];
    float time;
    float pad;
};

} // namespace

bool Renderer::init(HWND hwnd, std::string& error) {
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    ComPtr<ID3D11Device> dev;
    D3D_FEATURE_LEVEL fl{};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &dev,
                                   &fl, &context_);
    if (FAILED(hr)) {
        error = "D3D11CreateDevice failed";
        return false;
    }
    dev.As(&device_);
    ComPtr<IDXGIDevice> dxgi_dev;
    device_.As(&dxgi_dev);
    ComPtr<IDXGIAdapter> adapter;
    dxgi_dev->GetAdapter(&adapter);
    DXGI_ADAPTER_DESC ad{};
    adapter->GetDesc(&ad);
    luid_ = ad.AdapterLuid;
    ComPtr<IDXGIFactory2> factory;
    adapter->GetParent(IID_PPV_ARGS(&factory));

    RECT rc;
    GetClientRect(hwnd, &rc);
    width_ = static_cast<UINT>(std::max<LONG>(rc.right, 1));
    height_ = static_cast<UINT>(std::max<LONG>(rc.bottom, 1));
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = width_;
    sd.Height = height_;
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    hr = factory->CreateSwapChainForHwnd(device_.Get(), hwnd, &sd, nullptr, nullptr, &swap_chain_);
    if (FAILED(hr)) {
        error = "CreateSwapChainForHwnd failed";
        return false;
    }
    if (!create_targets()) {
        error = "render target creation failed";
        return false;
    }

    ComPtr<ID3DBlob> vs, ps1, ps2, err;
    auto compile = [&](const char* entry, const char* target, ComPtr<ID3DBlob>& out) {
        hr = D3DCompile(kShaders, std::strlen(kShaders), "demo.hlsl", nullptr, nullptr, entry, target, 0, 0, &out, &err);
        if (FAILED(hr)) error = err ? static_cast<const char*>(err->GetBufferPointer()) : "shader compile failed";
        return SUCCEEDED(hr);
    };
    if (!compile("vs", "vs_5_0", vs) || !compile("ps_scene", "ps_5_0", ps1) || !compile("ps_quad", "ps_5_0", ps2))
        return false;
    device_->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &vs_);
    device_->CreatePixelShader(ps1->GetBufferPointer(), ps1->GetBufferSize(), nullptr, &ps_scene_);
    device_->CreatePixelShader(ps2->GetBufferPointer(), ps2->GetBufferSize(), nullptr, &ps_quad_);

    D3D11_BUFFER_DESC cb{sizeof(Constants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
    device_->CreateBuffer(&cb, nullptr, &constants_);
    D3D11_SAMPLER_DESC smp{};
    smp.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; // 1:1 pixel mapping, no blur
    smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    device_->CreateSamplerState(&smp, &sampler_);
    D3D11_BLEND_DESC bd{};
    auto& rt = bd.RenderTarget[0];
    rt.BlendEnable = TRUE;
    rt.SrcBlend = D3D11_BLEND_ONE; // Chromium delivers premultiplied alpha
    rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = D3D11_BLEND_OP_ADD;
    rt.SrcBlendAlpha = D3D11_BLEND_ONE;
    rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    device_->CreateBlendState(&bd, &blend_premultiplied_);
    return true;
}

bool Renderer::create_targets() {
    rtv_.Reset();
    back_buffer_.Reset();
    if (FAILED(swap_chain_->GetBuffer(0, IID_PPV_ARGS(&back_buffer_)))) return false;
    return SUCCEEDED(device_->CreateRenderTargetView(back_buffer_.Get(), nullptr, &rtv_));
}

void Renderer::resize(UINT width, UINT height) {
    if (!swap_chain_ || width == 0 || height == 0 || (width == width_ && height == height_)) return;
    context_->OMSetRenderTargets(0, nullptr, nullptr);
    rtv_.Reset();
    back_buffer_.Reset();
    swap_chain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
    width_ = width;
    height_ = height;
    create_targets();
}

bool Renderer::ensure_texture(ViewTexture& t, int width, int height, DXGI_FORMAT format) {
    if (t.texture && t.width == width && t.height == height && t.format == format) return true;
    t = ViewTexture{};
    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(width);
    td.Height = static_cast<UINT>(height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = format; // CopyResource needs the producer's format (BGRA or RGBA)
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &t.texture))) return false;
    if (FAILED(device_->CreateShaderResourceView(t.texture.Get(), nullptr, &t.srv))) return false;
    t.width = width;
    t.height = height;
    t.format = format;
    return true;
}

void Renderer::on_frame(const msix::ui::Frame& f) {
    const auto t0 = std::chrono::steady_clock::now();
    ++frames_received_;
    ViewLayers& layers = views_[f.view];
    const bool popup = f.layer == msix::ui::FrameLayer::popup;
    if (popup && f.width <= 0) {
        layers.popup_visible = false; // the popup closed
        return;
    }
    if (f.width <= 0 || f.height <= 0) return;
    ViewTexture& t = popup ? layers.popup : layers.view;
    const DXGI_FORMAT format = f.format == msix::ui::FrameFormat::rgba8_premultiplied ? DXGI_FORMAT_R8G8B8A8_UNORM
                                                                                       : DXGI_FORMAT_B8G8R8A8_UNORM;
    if (f.shared_texture) {
        ComPtr<ID3D11Texture2D> shared;
        if (FAILED(device_->OpenSharedResource1(static_cast<HANDLE>(f.shared_texture), IID_PPV_ARGS(&shared)))) return;
        D3D11_TEXTURE2D_DESC sd{};
        shared->GetDesc(&sd);
        if (!ensure_texture(t, static_cast<int>(sd.Width), static_cast<int>(sd.Height), sd.Format)) return;
        context_->CopyResource(t.texture.Get(), shared.Get());
        // The handle is reused by the engine after this call returns; make the copy land now.
        context_->Flush();
        ++shared_frames_;
    } else if (f.pixels) {
        if (!ensure_texture(t, f.width, f.height, format)) return;
        if (f.dirty.empty()) {
            context_->UpdateSubresource(t.texture.Get(), 0, nullptr, f.pixels, static_cast<UINT>(f.stride), 0);
        } else {
            for (const auto& r : f.dirty) {
                D3D11_BOX box{static_cast<UINT>(r.x), static_cast<UINT>(r.y), 0, static_cast<UINT>(r.x + r.width),
                              static_cast<UINT>(r.y + r.height), 1};
                const auto* src = static_cast<const std::uint8_t*>(f.pixels) + static_cast<std::size_t>(r.y) * f.stride +
                                  static_cast<std::size_t>(r.x) * 4;
                context_->UpdateSubresource(t.texture.Get(), 0, &box, src, static_cast<UINT>(f.stride), 0);
            }
        }
    } else {
        return;
    }
    t.valid = true;
    if (popup) {
        layers.popup_rect = f.popup_rect;
        layers.popup_visible = true;
    }
    last_copy_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

void Renderer::forget(msix::ui::ViewId view) { views_.erase(view); }

void Renderer::render(double time_seconds, const std::vector<msix::ui::ViewInfo>& order) {
    if (!rtv_) return;
    D3D11_VIEWPORT vp{0, 0, static_cast<float>(width_), static_cast<float>(height_), 0, 1};
    context_->RSSetViewports(1, &vp);
    context_->OMSetRenderTargets(1, rtv_.GetAddressOf(), nullptr);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context_->VSSetShader(vs_.Get(), nullptr, 0);
    context_->VSSetConstantBuffers(0, 1, constants_.GetAddressOf());
    context_->PSSetConstantBuffers(0, 1, constants_.GetAddressOf());
    context_->PSSetSamplers(0, 1, sampler_.GetAddressOf());
    auto set_rect = [&](float x, float y, float w, float h) {
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(context_->Map(constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
        Constants c{{x, y, w, h}, {static_cast<float>(width_), static_cast<float>(height_)}, static_cast<float>(time_seconds), 0};
        std::memcpy(m.pData, &c, sizeof c);
        context_->Unmap(constants_.Get(), 0);
    };
    // Scene.
    context_->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    context_->PSSetShader(ps_scene_.Get(), nullptr, 0);
    set_rect(0, 0, static_cast<float>(width_), static_cast<float>(height_));
    context_->Draw(4, 0);
    // UI views, bottom to top.
    const float blend[4] = {0, 0, 0, 0};
    context_->OMSetBlendState(blend_premultiplied_.Get(), blend, 0xFFFFFFFF);
    context_->PSSetShader(ps_quad_.Get(), nullptr, 0);
    for (const auto& v : order) {
        if (!v.visible) continue;
        const auto it = views_.find(v.id);
        if (it == views_.end() || !it->second.view.valid) continue;
        const ViewTexture& t = it->second.view;
        context_->PSSetShaderResources(0, 1, t.srv.GetAddressOf());
        set_rect(static_cast<float>(v.bounds.x), static_cast<float>(v.bounds.y), static_cast<float>(t.width),
                 static_cast<float>(t.height));
        context_->Draw(4, 0);
        // An open popup (<select> list) is drawn above its view at popup_rect.
        const ViewTexture& p = it->second.popup;
        if (it->second.popup_visible && p.valid) {
            context_->PSSetShaderResources(0, 1, p.srv.GetAddressOf());
            set_rect(static_cast<float>(v.bounds.x + it->second.popup_rect.x),
                     static_cast<float>(v.bounds.y + it->second.popup_rect.y), static_cast<float>(p.width),
                     static_cast<float>(p.height));
            context_->Draw(4, 0);
        }
    }
    ID3D11ShaderResourceView* none = nullptr;
    context_->PSSetShaderResources(0, 1, &none);
    if (sample_pending_) {
        sample_valid_ = read_pixel(sample_x_, sample_y_, sample_);
        sample_pending_ = false;
    }
    swap_chain_->Present(1, 0);
}

bool Renderer::read_pixel(int x, int y, std::uint32_t& argb) {
    if (!back_buffer_ || x < 0 || y < 0 || x >= static_cast<int>(width_) || y >= static_cast<int>(height_)) return false;
    D3D11_TEXTURE2D_DESC td{};
    back_buffer_->GetDesc(&td);
    td.Width = 1;
    td.Height = 1;
    td.BindFlags = 0;
    td.Usage = D3D11_USAGE_STAGING;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    td.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &staging))) return false;
    D3D11_BOX box{static_cast<UINT>(x), static_cast<UINT>(y), 0, static_cast<UINT>(x + 1), static_cast<UINT>(y + 1), 1};
    context_->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, back_buffer_.Get(), 0, &box);
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    std::memcpy(&argb, m.pData, 4); // BGRA in memory = 0xAARRGGBB as uint32 (little endian)
    context_->Unmap(staging.Get(), 0);
    return true;
}

} // namespace demo
