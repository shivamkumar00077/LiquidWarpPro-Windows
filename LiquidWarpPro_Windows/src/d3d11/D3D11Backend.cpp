#include "lwp/WarpTypes.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace lwp {
namespace {

struct alignas(16) D3DUniforms {
    int width, height; float timeSec; int isTransition;
    float transProgress; int aePreset; float presetIntensity, warpAmount;
    float warpSpeed, warpScale, fluidity, smoothness;
    float horizWarp, vertWarp, swirl, turbulence;
    float displacement, waveAmount, elasticStretch, elasticity;
    float autoStretch, rgbSplit, animSpeed, evolution;
    float directionDeg, phase; int randomSeed; float beatPulse;
    float beatBpm, motionBlur, detailPreserve, dreamyBloom;
    int edgeMode, quality, pad0, pad1;
};

DXGI_FORMAT toDxgi(PixelFormat fmt) {
    if (fmt == PixelFormat::RGBA32F) return DXGI_FORMAT_R32G32B32A32_FLOAT;
    if (fmt == PixelFormat::RGBA16F) return DXGI_FORMAT_R16G16B16A16_FLOAT;
    if (fmt == PixelFormat::RGBA8)   return DXGI_FORMAT_R8G8B8A8_UNORM;
    return DXGI_FORMAT_UNKNOWN;
}

class D3D11Backend final : public RenderBackend {
public:
    explicit D3D11Backend(const std::string& resDir) {
        D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &fl, 1, D3D11_SDK_VERSION, &dev_, nullptr, &ctx_))) return;

        std::wstring wpath(resDir.begin(), resDir.end());
        wpath += L"\\LiquidWarp.hlsl";
        ComPtr<ID3DBlob> csBlob, errBlob;
        if (FAILED(D3DCompileFromFile(wpath.c_str(), nullptr, nullptr, "CSMain", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &csBlob, &errBlob))) return;
        if (FAILED(dev_->CreateComputeShader(csBlob->GetBufferPointer(), csBlob->GetBufferSize(), nullptr, &cs_))) return;

        D3D11_BUFFER_DESC cbd{};
        cbd.ByteWidth = sizeof(D3DUniforms);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(dev_->CreateBuffer(&cbd, nullptr, &cbuf_))) return;

        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        if (FAILED(dev_->CreateSamplerState(&sd, &samp_))) return;
    }

    const char* name() const override { return "Windows Direct3D 11 GPU Backend"; }
    bool isAvailable() const override { return dev_ && ctx_ && cs_ && cbuf_ && samp_; }

    bool render(const ImageView& srcA, const ImageView* srcB, ImageView& dst, const WarpParams& p) override {
        if (!isAvailable() || !srcA.isValid() || !dst.isValid() || srcA.width != dst.width || srcA.height != dst.height) return false;
        DXGI_FORMAT fmtA = toDxgi(srcA.format), fmtOut = toDxgi(dst.format);
        if (fmtA == DXGI_FORMAT_UNKNOWN || fmtOut == DXGI_FORMAT_UNKNOWN) return false;

        auto makeSRV = [&](const ImageView& iv, DXGI_FORMAT fmt, ComPtr<ID3D11ShaderResourceView>& srv) -> bool {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = iv.width; td.Height = iv.height; td.MipLevels = 1; td.ArraySize = 1;
            td.Format = fmt; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA init{ iv.data, UINT(iv.rowBytes), 0 };
            ComPtr<ID3D11Texture2D> tex;
            if (FAILED(dev_->CreateTexture2D(&td, &init, &tex))) return false;
            return SUCCEEDED(dev_->CreateShaderResourceView(tex.Get(), nullptr, &srv));
        };

        ComPtr<ID3D11ShaderResourceView> srvA, srvB;
        if (!makeSRV(srcA, fmtA, srvA)) return false;
        if (srcB && srcB->isValid() && srcB->width == dst.width && srcB->height == dst.height && toDxgi(srcB->format) != DXGI_FORMAT_UNKNOWN) {
            if (!makeSRV(*srcB, toDxgi(srcB->format), srvB)) srvB = srvA;
        } else {
            srvB = srvA;
        }

        D3D11_TEXTURE2D_DESC otd{};
        otd.Width = dst.width; otd.Height = dst.height; otd.MipLevels = 1; otd.ArraySize = 1;
        otd.Format = fmtOut; otd.SampleDesc.Count = 1; otd.Usage = D3D11_USAGE_DEFAULT; otd.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        ComPtr<ID3D11Texture2D> outTex;
        ComPtr<ID3D11UnorderedAccessView> uav;
        if (FAILED(dev_->CreateTexture2D(&otd, nullptr, &outTex))) return false;
        if (FAILED(dev_->CreateUnorderedAccessView(outTex.Get(), nullptr, &uav))) return false;

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(ctx_->Map(cbuf_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
        D3DUniforms u{
            dst.width, dst.height, p.timeSec, p.isTransition,
            p.transProgress, p.aePreset, p.presetIntensity, p.warpAmount,
            p.warpSpeed, p.warpScale, p.fluidity, p.smoothness,
            p.horizWarp, p.vertWarp, p.swirl, p.turbulence,
            p.displacement, p.waveAmount, p.elasticStretch, p.elasticity,
            p.autoStretch, p.rgbSplit, p.animSpeed, p.evolution,
            p.directionDeg, p.phase, p.randomSeed, p.beatPulse,
            p.beatBpm, p.motionBlur, p.detailPreserve, p.dreamyBloom,
            p.edgeMode, p.quality, 0, 0
        };
        std::memcpy(mapped.pData, &u, sizeof(D3DUniforms));
        ctx_->Unmap(cbuf_.Get(), 0);

        ID3D11ShaderResourceView* srvs[2] = { srvA.Get(), srvB.Get() };
        ID3D11UnorderedAccessView* uavs[1] = { uav.Get() };
        ID3D11Buffer* cbs[1] = { cbuf_.Get() };
        ID3D11SamplerState* samps[1] = { samp_.Get() };

        ctx_->CSSetShader(cs_.Get(), nullptr, 0);
        ctx_->CSSetShaderResources(0, 2, srvs);
        ctx_->CSSetUnorderedAccessViews(0, 1, uavs, nullptr);
        ctx_->CSSetConstantBuffers(0, 1, cbs);
        ctx_->CSSetSamplers(0, 1, samps);
        ctx_->Dispatch((dst.width + 15) / 16, (dst.height + 15) / 16, 1);

        ID3D11UnorderedAccessView* nullUav[1] = { nullptr };
        ctx_->CSSetUnorderedAccessViews(0, 1, nullUav, nullptr);

        D3D11_TEXTURE2D_DESC std{};
        std.Width = dst.width; std.Height = dst.height; std.MipLevels = 1; std.ArraySize = 1;
        std.Format = fmtOut; std.SampleDesc.Count = 1; std.Usage = D3D11_USAGE_STAGING; std.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> stageTex;
        if (FAILED(dev_->CreateTexture2D(&std, nullptr, &stageTex))) return false;
        ctx_->CopyResource(stageTex.Get(), outTex.Get());

        D3D11_MAPPED_SUBRESOURCE readMap{};
        if (FAILED(ctx_->Map(stageTex.Get(), 0, D3D11_MAP_READ, 0, &readMap))) return false;
        for (int y = 0; y < dst.height; ++y) {
            std::memcpy(static_cast<uint8_t*>(dst.data) + size_t(y) * dst.rowBytes,
                        static_cast<const uint8_t*>(readMap.pData) + size_t(y) * readMap.RowPitch,
                        std::min(UINT(dst.rowBytes), readMap.RowPitch));
        }
        ctx_->Unmap(stageTex.Get(), 0);
        return true;
    }

private:
    ComPtr<ID3D11Device> dev_;
    ComPtr<ID3D11DeviceContext> ctx_;
    ComPtr<ID3D11ComputeShader> cs_;
    ComPtr<ID3D11Buffer> cbuf_;
    ComPtr<ID3D11SamplerState> samp_;
};

} // namespace

std::unique_ptr<RenderBackend> createD3D11Backend(const std::string& resDir) {
    return std::make_unique<D3D11Backend>(resDir);
}

} // namespace lwp
