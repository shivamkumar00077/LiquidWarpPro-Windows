#include "lwp/WarpTypes.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>

namespace lwp {
namespace {

inline float clampf(float v, float lo, float hi) { return std::max(lo, std::min(v, hi)); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float fractf(float x) { return x - std::floor(x); }
inline float smoothstepf(float e0, float e1, float x) {
    float t = clampf((x - e0) / std::max(1e-5f, e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline void hash22(float px, float py, int seed, float& ox, float& oy) {
    float s = static_cast<float>(seed) * 17.13f;
    float d1 = px * 127.1f + py * 311.7f + s;
    float d2 = px * 269.5f + py * 183.3f - s;
    ox = -1.0f + 2.0f * fractf(std::sin(d1) * 43758.5453123f);
    oy = -1.0f + 2.0f * fractf(std::sin(d2) * 43758.5453123f);
}

inline float gradNoise(float px, float py, int seed) {
    float ix = std::floor(px), iy = std::floor(py);
    float fx = px - ix, fy = py - iy;
    float ux = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f);
    float uy = fy * fy * fy * (fy * (fy * 6.0f - 15.0f) + 10.0f);
    float ax, ay, bx, by, cx, cy, dx, dy;
    hash22(ix, iy, seed, ax, ay); hash22(ix + 1.0f, iy, seed, bx, by);
    hash22(ix, iy + 1.0f, seed, cx, cy); hash22(ix + 1.0f, iy + 1.0f, seed, dx, dy);
    return lerpf(lerpf(ax * fx + ay * fy, bx * (fx - 1.0f) + by * fy, ux),
                 lerpf(cx * fx + cy * (fy - 1.0f), dx * (fx - 1.0f) + dy * (fy - 1.0f), ux), uy);
}

inline float cutVelocityCurve(float prog) {
    float s = std::sin(clampf(prog, 0.0f, 1.0f) * 3.14159265f);
    return s * s * s;
}

inline float signedCutSweep(float prog, float elasticity) {
    float x = clampf(prog, 0.0f, 1.0f);
    if (x < 0.5f) return std::pow(x * 2.0f, 4.0f);
    float u = (x - 0.5f) * 2.0f;
    return -(std::pow(1.0f - u, 4.0f) - std::exp(-u * 6.0f) * std::sin(u * 14.0f) * 0.14f * elasticity);
}

inline void computeWarpedUVCPU(float u, float v, float t, float prog, const WarpParams& p, float aspect, float& outU, float& outV, float& flashBoost) {
    flashBoost = 0.0f;
    float evol = t * p.warpSpeed * p.animSpeed + p.evolution + p.phase;
    float radDir = p.directionDeg * 0.0174532925f;
    float flowX = std::cos(radDir), flowY = std::sin(radDir);
    float cx = (u - 0.5f) * aspect, cy = v - 0.5f;
    float r = std::hypot(cx, cy);

    if (p.aePreset > 0) {
        int pr = p.aePreset;
        float inten = p.presetIntensity;
        float cyc = (p.isTransition == 1) ? prog : fractf(t * p.animSpeed);
        float bell = cutVelocityCurve(cyc) * inten;
        float sweep = signedCutSweep(cyc, p.elasticity) * inten;

        if (pr == 1) {
            float z = (cyc < 0.5f) ? lerpf(1.0f, 2.35f, std::pow(cyc * 2.0f, 3.5f)) : lerpf(0.42f, 1.0f, 1.0f - std::pow(1.0f - (cyc - 0.5f) * 2.0f, 4.0f));
            float d = std::max(0.15f, lerpf(1.0f, z, inten)) * (1.0f + bell * 0.35f * r * r);
            cx /= d; cy /= d;
        } else if (pr == 2) {
            float z = (cyc < 0.5f) ? lerpf(1.0f, 0.42f, std::pow(cyc * 2.0f, 3.5f)) : lerpf(2.35f, 1.0f, 1.0f - std::pow(1.0f - (cyc - 0.5f) * 2.0f, 4.0f));
            float d = std::max(0.15f, lerpf(1.0f, z, inten));
            cx = (cx / d) * (1.0f + bell * 0.25f * r * r); cy = (cy / d) * (1.0f + bell * 0.25f * r * r);
        } else if (pr == 3) {
            float z = std::max(0.2f, 1.0f + bell * 0.85f + sweep * 0.45f); cx /= z; cy /= z;
        } else if (pr == 4) {
            float d = (1.0f + bell * 1.45f) * (1.0f + bell * 0.45f * r * r); cx /= d; cy /= d;
        } else if (pr == 5) {
            float sx = std::exp2(bell * 1.35f); cx = (cx / sx) + sweep * 0.55f * aspect; cy *= sx * 0.85f + 0.15f;
        } else if (pr == 6) {
            float sy = std::exp2(bell * 1.35f); cy = (cy / sy) + sweep * 0.55f; cx *= sy * 0.85f + 0.15f;
        } else if (pr == 7) {
            float s = std::exp2(sweep * 1.15f); cx /= s; cy *= s;
        } else if (pr == 8) {
            cx += std::sin(v * 9.42f + evol * 8.0f) * 0.06f * bell * aspect;
            cy += std::cos(u * 9.42f - evol * 8.0f) * 0.06f * bell;
            cx /= (1.0f + bell * 0.28f); cy /= (1.0f + bell * 0.28f);
        } else if (pr == 9) {
            cx += gradNoise(cx * 2.2f + evol, cy * 2.2f, p.randomSeed) * (0.26f * bell);
            cy += gradNoise(cx * 2.2f, cy * 2.2f + evol, p.randomSeed + 19) * (0.26f * bell);
        } else if (pr == 10) {
            float nx = gradNoise(cx * 1.4f, cy * 1.4f + evol * 0.7f, p.randomSeed);
            cy -= (std::fabs(nx) * 0.32f + 0.12f) * bell; cx += nx * 0.14f * bell;
        } else if (pr == 11) {
            float rip = std::sin(r * 18.0f - cyc * 12.56f) * std::exp(-r * 1.8f);
            float len = std::max(1e-4f, r);
            cx += (cx / len) * (rip * 0.14f * bell); cy += (cy / len) * (rip * 0.14f * bell);
        } else if (pr == 12) {
            float d = 1.0f + bell * 0.55f * r * r; cx = (cx / d) + std::sin(v * 3.14159f) * 0.12f * sweep * aspect; cy /= d;
        } else if (pr == 13) {
            cx += std::sin(v * 6.28318f + cyc * 6.28318f) * 0.18f * bell * aspect + sweep * 0.45f * aspect;
        } else if (pr == 14) {
            cy += std::sin(u * 6.28318f + cyc * 6.28318f) * 0.18f * bell + sweep * 0.45f;
        } else if (pr == 15) {
            float ang = sweep * 2.6f * std::exp(-r * 1.4f), cs = std::cos(ang), sn = std::sin(ang);
            float rx = (cx * cs - cy * sn) / (1.0f + bell * 0.35f), ry = (cx * sn + cy * cs) / (1.0f + bell * 0.35f);
            cx = rx; cy = ry;
        } else if (pr == 16) {
            float ang = sweep * 0.55f, cs = std::cos(ang), sn = std::sin(ang), d = 1.0f + bell * 0.65f * r * r;
            float rx = (cx * cs - cy * sn) / d, ry = (cx * sn + cy * cs) / d; cx = rx; cy = ry;
        } else if (pr == 17) {
            cx = (cx + std::sin(cyc * 38.0f) * 0.06f * bell * aspect) / (1.0f + bell * 0.32f);
            cy = (cy + std::cos(cyc * 31.0f) * 0.05f * bell) / (1.0f + bell * 0.32f);
        } else if (pr == 18) {
            cx = (cx + sweep * 0.85f * aspect) / std::exp2(bell * 0.55f);
        } else if (pr == 19) {
            cx = (cx - sweep * 0.85f * aspect) / std::exp2(bell * 0.55f);
        } else if (pr == 20) {
            cx = (cx + sweep * 0.65f * aspect) / (1.0f + bell * 0.25f); cy = (cy - sweep * 0.65f) / (1.0f + bell * 0.25f);
        } else if (pr == 21) {
            float d = 1.0f + bell * 0.45f * (1.0f + r * r); cx /= d; cy /= d;
        } else if (pr == 22) {
            cx /= std::exp2(bell * 1.15f); cy /= (1.0f + bell * 0.25f);
        } else if (pr == 23) {
            cx /= (1.0f + bell * 0.42f); cy /= (1.0f + bell * 0.42f); flashBoost = bell * 0.85f;
        } else {
            float nx = gradNoise(cx * 1.8f + evol, cy * 1.8f, p.randomSeed);
            cx = (cx + nx * 0.14f * bell) / (1.0f + bell * 0.22f); cy = (cy - nx * 0.14f * bell) / (1.0f + bell * 0.22f);
            flashBoost = bell * 0.35f;
        }

        outU = cx / aspect + 0.5f; outV = cy + 0.5f;
        return;
    }

    float bFreq = std::max(10.0f, p.beatBpm) / 60.0f;
    float bPhase = fractf(t * bFreq + p.phase);
    float eNorm = clampf(p.elasticity, 0.0f, 1.5f) / 1.5f;
    float springWave = std::exp(-bPhase * lerpf(6.5f, 2.8f, eNorm)) * std::cos(bPhase * lerpf(8.0f, 18.0f, eNorm));
    float altSign = (std::fmod(std::floor(t * bFreq + p.phase), 2.0f) < 0.5f) ? 1.0f : -1.0f;
    float autoS = p.autoStretch * altSign * (0.45f * springWave + 0.25f * std::sin(t * bFreq * 3.14159265f));
    float manualS = p.elasticStretch * (1.0f + 0.35f * p.elasticity * std::sin(evol * 7.5f) * std::exp(-fractf(evol) * 2.5f));
    float stretchScaleX = std::exp2(clampf(manualS + autoS, -1.25f, 1.25f) * 0.85f);
    cx /= stretchScaleX; cy *= stretchScaleX;
    r = std::hypot(cx, cy);

    float pulseEnv = std::exp(-bPhase * 5.2f) * std::sin(std::min(1.0f, bPhase * 12.0f) * 1.5707963f);
    float dPulse = (1.0f + p.beatPulse * 0.14f * pulseEnv) * (1.0f + p.beatPulse * 0.18f * pulseEnv * r * r);
    cx /= dPulse; cy /= dPulse;

    float effScale = std::max(0.25f, p.warpScale * lerpf(1.35f, 0.55f, clampf(p.smoothness, 0.0f, 1.0f)));
    float stX = cx * effScale - flowX * (evol * 0.35f), stY = cy * effScale - flowY * (evol * 0.35f);
    int octaves = (p.quality == 0) ? 2 : ((p.quality == 1) ? 3 : 4);
    float amp = 0.65f, freq = 1.0f, dispX = 0.0f, dispY = 0.0f, carryX = 0.0f, carryY = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        float qx = stX * freq + carryX * (p.fluidity * 1.45f) + evol * 0.28f;
        float qy = stY * freq + carryY * (p.fluidity * 1.45f) - evol * 0.22f;
        float nx = gradNoise(qx, qy + evol * 0.15f, p.randomSeed + i * 31);
        float ny = gradNoise(qx + 4.7f, qy + 1.9f - evol * 0.15f, p.randomSeed + i * 31 + 17);
        float lx = lerpf(nx, std::fabs(nx) * 2.0f - 0.5f, clampf(p.turbulence, 0.0f, 1.0f));
        float ly = lerpf(ny, std::fabs(ny) * 2.0f - 0.5f, clampf(p.turbulence, 0.0f, 1.0f));
        dispX += lx * amp; dispY += ly * amp;
        carryX = lerpf(carryX, lx, clampf(p.fluidity, 0.0f, 1.0f)); carryY = lerpf(carryY, ly, clampf(p.fluidity, 0.0f, 1.0f));
        freq *= lerpf(2.05f, 1.55f, clampf(p.smoothness, 0.0f, 1.0f)); amp *= lerpf(0.52f, 0.26f, clampf(p.smoothness, 0.0f, 1.0f));
    }

    float wavePhase = evol * 2.8f + p.phase * 6.2831853f;
    float wx = std::sin(v * 3.14159265f * std::max(0.5f, p.warpScale) + wavePhase) * (p.waveAmount * 0.055f);
    float wy = std::cos(u * 3.14159265f * std::max(0.5f, p.warpScale) - wavePhase * 0.85f) * (p.waveAmount * 0.055f);
    float swAng = p.swirl * 2.2f * std::exp(-r * 2.0f), cs = std::cos(swAng), sn = std::sin(swAng);
    float marginZoom = 1.0f + clampf(p.warpAmount * 0.05f + p.waveAmount * 0.03f, 0.0f, 0.12f);
    float sx = (cx * cs - cy * sn) / marginZoom, sy = (cx * sn + cy * cs) / marginZoom;
    float strength = p.warpAmount * 0.16f;
    outU = (sx / aspect + 0.5f) + (dispX * strength + wx) * (p.horizWarp / aspect) + (flowX / aspect) * (p.displacement * 0.22f);
    outV = (sy + 0.5f) + (dispY * strength + wy) * p.vertWarp + flowY * (p.displacement * 0.22f);
}

inline Float4 sampleBilinear(const std::vector<Float4>& img, int w, int h, float u, float v, int edgeMode) {
    if (edgeMode == 0) { u = clampf(u, 0.0f, 1.0f); v = clampf(v, 0.0f, 1.0f); }
    else if (edgeMode == 1) {
        float tu = std::fmod(std::fabs(u), 2.0f), tv = std::fmod(std::fabs(v), 2.0f);
        u = (tu > 1.0f) ? (2.0f - tu) : tu; v = (tv > 1.0f) ? (2.0f - tv) : tv;
    } else if (edgeMode == 2) { u = fractf(u); v = fractf(v); }
    else if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) return Float4{};

    float fx = u * w - 0.5f, fy = v * h - 0.5f;
    int x0 = std::max(0, std::min(int(std::floor(fx)), w - 1)), y0 = std::max(0, std::min(int(std::floor(fy)), h - 1));
    int x1 = std::max(0, std::min(x0 + 1, w - 1)), y1 = std::max(0, std::min(y0 + 1, h - 1));
    float tx = fx - std::floor(fx), ty = fy - std::floor(fy);
    const Float4 &c00 = img[y0 * w + x0], &c10 = img[y0 * w + x1], &c01 = img[y1 * w + x0], &c11 = img[y1 * w + x1];
    return {
        lerpf(lerpf(c00.r, c10.r, tx), lerpf(c01.r, c11.r, tx), ty),
        lerpf(lerpf(c00.g, c10.g, tx), lerpf(c01.g, c11.g, tx), ty),
        lerpf(lerpf(c00.b, c10.b, tx), lerpf(c01.b, c11.b, tx), ty),
        lerpf(lerpf(c00.a, c10.a, tx), lerpf(c01.a, c11.a, tx), ty)
    };
}

inline uint16_t f2h(float f) {
    uint32_t x = 0; std::memcpy(&x, &f, 4);
    uint32_t s = (x >> 16) & 0x8000u, m = x & 0x7FFFFFu; int32_t e = int32_t((x >> 23) & 0xFFu) - 112;
    return (e <= 0) ? uint16_t(s) : ((e >= 31) ? uint16_t(s | 0x7C00u) : uint16_t(s | (uint32_t(e) << 10) | (m >> 13)));
}
inline float h2f(uint16_t h) {
    uint32_t s = uint32_t(h & 0x8000u) << 16, e = (h >> 10) & 0x1Fu, m = h & 0x3FFu;
    uint32_t o = (e == 0) ? s : ((e == 31) ? (s | 0x7F800000u | (m << 13)) : (s | ((e + 112u) << 23) | (m << 13)));
    float f = 0.0f; std::memcpy(&f, &o, 4); return f;
}

void unpackImage(const ImageView& src, std::vector<Float4>& out) {
    int w = src.width, h = src.height;
    out.resize(size_t(w) * h);
    for (int y = 0; y < h; ++y) {
        const uint8_t* row = static_cast<const uint8_t*>(src.data) + size_t(y) * src.rowBytes;
        Float4* dstRow = &out[size_t(y) * w];
        if (src.format == PixelFormat::RGBA32F) {
            const float* f = reinterpret_cast<const float*>(row);
            for (int x = 0; x < w; ++x) dstRow[x] = {f[x*4], f[x*4+1], f[x*4+2], f[x*4+3]};
        } else if (src.format == PixelFormat::RGBA16F) {
            const uint16_t* hf = reinterpret_cast<const uint16_t*>(row);
            for (int x = 0; x < w; ++x) dstRow[x] = {h2f(hf[x*4]), h2f(hf[x*4+1]), h2f(hf[x*4+2]), h2f(hf[x*4+3])};
        } else {
            for (int x = 0; x < w; ++x) dstRow[x] = {row[x*4]/255.f, row[x*4+1]/255.f, row[x*4+2]/255.f, row[x*4+3]/255.f};
        }
    }
}

class CpuBackend final : public RenderBackend {
public:
    const char* name() const override { return "CPU Fallback Backend"; }
    bool isAvailable() const override { return true; }
    bool render(const ImageView& srcA, const ImageView* srcB, ImageView& dst, const WarpParams& p) override {
        if (!srcA.isValid() || !dst.isValid() || srcA.width != dst.width || srcA.height != dst.height) return false;
        int w = srcA.width, h = srcA.height;
        std::vector<Float4> frameA, frameB;
        unpackImage(srcA, frameA);
        bool hasB = (srcB && srcB->isValid() && srcB->width == w && srcB->height == h);
        if (hasB) unpackImage(*srcB, frameB);

        float aspect = float(w) / std::max(1.0f, float(h));
        int blurSamples = (p.motionBlur <= 0.001f) ? 1 : ((p.quality == 0) ? 6 : ((p.quality == 1) ? 12 : 24));
        float shutterSpan = 0.036f * clampf(p.motionBlur, 0.0f, 2.0f);

        unsigned int nth = std::max(1u, std::min(8u, std::thread::hardware_concurrency() / 2u));
        std::vector<std::thread> pool;
        for (unsigned int tid = 0; tid < nth; ++tid) {
            int y0 = (h * int(tid)) / int(nth), y1 = (h * int(tid + 1)) / int(nth);
            pool.emplace_back([&, y0, y1]() {
                for (int y = y0; y < y1; ++y) {
                    uint8_t* drow = static_cast<uint8_t*>(dst.data) + size_t(y) * dst.rowBytes;
                    float bv = (y + 0.5f) / h;
                    for (int x = 0; x < w; ++x) {
                        float bu = (x + 0.5f) / w;
                        Float4 acc{}; float ws = 0.0f, flashSum = 0.0f;
                        for (int s = 0; s < blurSamples; ++s) {
                            float frac = (blurSamples == 1) ? 0.0f : (float(s) / (blurSamples - 1) - 0.5f);
                            float wt = std::exp(-2.0f * frac * frac);
                            float sampleT = p.timeSec + frac * shutterSpan;
                            float sampleProg = clampf(p.transProgress + frac * (shutterSpan * 0.85f), 0.0f, 1.0f);
                            float wu = 0.0f, wv = 0.0f, flash = 0.0f;
                            computeWarpedUVCPU(bu, bv, sampleT, sampleProg, p, aspect, wu, wv, flash);
                            Float4 c = sampleBilinear(frameA, w, h, wu, wv, p.edgeMode);
                            if (p.isTransition == 1 && hasB) {
                                float progB = clampf(1.0f - sampleProg, 0.0f, 1.0f);
                                float wuB = 0.0f, wvB = 0.0f, flashB = 0.0f;
                                computeWarpedUVCPU(bu, bv, sampleT, progB, p, aspect, wuB, wvB, flashB);
                                int pr = p.aePreset;
                                bool isDir = (pr == 5 || pr == 6 || pr == 7 || pr == 12 || pr == 13 || pr == 14 || pr == 15 || pr == 16 || pr == 18 || pr == 19 || pr == 20);
                                float fWuB = isDir ? (bu - (wuB - bu)) : wuB;
                                float fWvB = isDir ? (bv - (wvB - bv)) : wvB;
                                Float4 cb = sampleBilinear(frameB, w, h, fWuB, fWvB, p.edgeMode);
                                float bl = smoothstepf(0.42f, 0.58f, sampleProg);
                                c = {lerpf(c.r, cb.r, bl), lerpf(c.g, cb.g, bl), lerpf(c.b, cb.b, bl), lerpf(c.a, cb.a, bl)};
                                flash = lerpf(flash, flashB, bl);
                            }
                            acc.r += c.r * wt; acc.g += c.g * wt; acc.b += c.b * wt; acc.a += c.a * wt;
                            flashSum += flash * wt; ws += wt;
                        }
                        float inv = 1.0f / std::max(0.0001f, ws);
                        Float4 res{acc.r * inv + flashSum * inv, acc.g * inv + flashSum * inv, acc.b * inv + flashSum * inv, acc.a * inv};
                        if (dst.format == PixelFormat::RGBA32F) {
                            float* f = reinterpret_cast<float*>(drow); f[x*4]=res.r; f[x*4+1]=res.g; f[x*4+2]=res.b; f[x*4+3]=res.a;
                        } else if (dst.format == PixelFormat::RGBA16F) {
                            uint16_t* hf = reinterpret_cast<uint16_t*>(drow); hf[x*4]=f2h(res.r); hf[x*4+1]=f2h(res.g); hf[x*4+2]=f2h(res.b); hf[x*4+3]=f2h(res.a);
                        } else {
                            drow[x*4]=uint8_t(clampf(res.r,0.f,1.f)*255.f+0.5f); drow[x*4+1]=uint8_t(clampf(res.g,0.f,1.f)*255.f+0.5f);
                            drow[x*4+2]=uint8_t(clampf(res.b,0.f,1.f)*255.f+0.5f); drow[x*4+3]=uint8_t(clampf(res.a,0.f,1.f)*255.f+0.5f);
                        }
                    }
                }
            });
        }
        for (auto& t : pool) t.join();
        return true;
    }
};

} // namespace

std::unique_ptr<RenderBackend> createCpuBackend() {
    return std::make_unique<CpuBackend>();
}

} // namespace lwp
