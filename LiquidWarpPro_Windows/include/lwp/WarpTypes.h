#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace lwp {

enum class PixelFormat : int { RGBA8 = 0, RGBA16F = 1, RGBA32F = 2, Unsupported = -1 };

struct ImageView {
    void* data = nullptr;
    int width = 0;
    int height = 0;
    int rowBytes = 0;
    PixelFormat format = PixelFormat::Unsupported;
    bool isValid() const {
        return data != nullptr && width > 0 && height > 0 && rowBytes > 0 && format != PixelFormat::Unsupported;
    }
};

struct WarpParams {
    int width = 0;
    int height = 0;
    float timeSec = 0.0f;

    // Transition mode support (0 = Filter/Clip mode, 1 = Cut Transition between Clip A & Clip B)
    int isTransition = 0;
    float transProgress = 0.0f;

    // MAIN CONTROLS
    int aePreset = 0;            // 0 = Custom Manual Controls, 1..24 = AE Smooth Transition & Velocity Presets
    float presetIntensity = 1.0f;
    float warpAmount = 0.42f;
    float warpSpeed = 1.0f;
    float warpScale = 1.35f;
    float fluidity = 0.80f;
    float smoothness = 0.85f;

    // DISTORTION
    float horizWarp = 1.0f;
    float vertWarp = 1.0f;
    float swirl = 0.0f;
    float turbulence = 0.12f;
    float displacement = 0.0f;
    float waveAmount = 0.35f;
    float elasticStretch = 0.0f;
    float elasticity = 0.85f;
    float autoStretch = 0.0f;
    float rgbSplit = 0.0f;       // Chromatic prism warp aberration

    // ANIMATION
    float animSpeed = 1.0f;
    float evolution = 0.0f;
    float directionDeg = 0.0f;
    float phase = 0.0f;
    int randomSeed = 42;
    float beatPulse = 0.45f;
    float beatBpm = 120.0f;

    // IMAGE QUALITY
    float motionBlur = 0.45f;
    float detailPreserve = 0.25f;
    float dreamyBloom = 0.25f;
    int edgeMode = 1;
    int quality = 1;
};

struct Float4 { float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f; };

class RenderBackend {
public:
    virtual ~RenderBackend() = default;
    virtual const char* name() const = 0;
    virtual bool isAvailable() const = 0;
    virtual bool render(const ImageView& srcA, const ImageView* srcB, ImageView& dst, const WarpParams& p) = 0;
};

std::unique_ptr<RenderBackend> createD3D11Backend(const std::string& resourceDir);
std::unique_ptr<RenderBackend> createCpuBackend();

} // namespace lwp
