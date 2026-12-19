#ifndef kOfxImageEffectPropGrouping
#define kOfxImageEffectPropGrouping "OfxImageEffectPropGrouping"
#endif
#ifndef kOfxImagePropPixelDepth
#define kOfxImagePropPixelDepth "OfxImagePropPixelDepth"
#endif

#include "ofxCore.h"
#include "ofxImageEffect.h"
#include "ofxParam.h"
#include "ofxProperty.h"
#include "lwp/WarpTypes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <windows.h>
#include <memory>
#include <mutex>
#include <string>

#define OFX_EXPORT extern "C" __declspec(dllexport)

namespace {

OfxHost* gHost = nullptr;
const OfxPropertySuiteV1* gProp = nullptr;
const OfxImageEffectSuiteV1* gFx = nullptr;
const OfxParameterSuiteV1* gParam = nullptr;
std::mutex gMtx;
std::unique_ptr<lwp::RenderBackend> gD3D;
std::unique_ptr<lwp::RenderBackend> gCpu;

std::string getResourceDir() {
    HMODULE hm = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(&getResourceDir), &hm)) {
        char p[MAX_PATH] = {0};
        if (GetModuleFileNameA(hm, p, MAX_PATH) > 0) {
            std::string str(p);
            size_t a = str.find_last_of("\\/");
            if (a != std::string::npos) {
                size_t b = str.find_last_of("\\/", a - 1);
                if (b != std::string::npos) return str.substr(0, b) + "\\Resources";
            }
        }
    }
    return ".";
}

lwp::RenderBackend* getD3D() {
    std::lock_guard<std::mutex> lk(gMtx);
    if (!gD3D) gD3D = lwp::createD3D11Backend(getResourceDir());
    return (gD3D && gD3D->isAvailable()) ? gD3D.get() : nullptr;
}

lwp::RenderBackend* getCpu() {
    std::lock_guard<std::mutex> lk(gMtx);
    if (!gCpu) gCpu = lwp::createCpuBackend();
    return gCpu.get();
}

lwp::PixelFormat getFmt(const char* d, int w, int rb) {
    if (d) {
        if (std::strcmp(d, kOfxBitDepthFloat) == 0) return lwp::PixelFormat::RGBA32F;
        if (std::strcmp(d, kOfxBitDepthHalf) == 0)  return lwp::PixelFormat::RGBA16F;
        if (std::strcmp(d, kOfxBitDepthByte) == 0)  return lwp::PixelFormat::RGBA8;
    }
    int bpp = (w > 0) ? (rb / w) : 4;
    return (bpp >= 16) ? lwp::PixelFormat::RGBA32F : ((bpp >= 8) ? lwp::PixelFormat::RGBA16F : ((bpp >= 4) ? lwp::PixelFormat::RGBA8 : lwp::PixelFormat::Unsupported));
}

void defineGroup(OfxParamSetHandle ps, const char* name, const char* label) {
    OfxPropertySetHandle p = nullptr;
    gParam->paramDefine(ps, kOfxParamTypeGroup, name, &p);
    gProp->propSetString(p, kOfxPropLabel, 0, label);
    gProp->propSetInt(p, kOfxParamPropGroupOpen, 0, 1);
}

void addDbl(OfxParamSetHandle ps, const char* group, const char* name, const char* label, double def, double mn, double mx) {
    OfxPropertySetHandle p = nullptr;
    gParam->paramDefine(ps, kOfxParamTypeDouble, name, &p);
    gProp->propSetString(p, kOfxPropLabel, 0, label);
    gProp->propSetString(p, kOfxParamPropParent, 0, group);
    gProp->propSetDouble(p, kOfxParamPropDefault, 0, def);
    gProp->propSetDouble(p, kOfxParamPropMin, 0, mn);
    gProp->propSetDouble(p, kOfxParamPropMax, 0, mx);
    gProp->propSetDouble(p, kOfxParamPropDisplayMin, 0, mn);
    gProp->propSetDouble(p, kOfxParamPropDisplayMax, 0, mx);
}

void addInt(OfxParamSetHandle ps, const char* group, const char* name, const char* label, int def, int mn, int mx) {
    OfxPropertySetHandle p = nullptr;
    gParam->paramDefine(ps, kOfxParamTypeInteger, name, &p);
    gProp->propSetString(p, kOfxPropLabel, 0, label);
    gProp->propSetString(p, kOfxParamPropParent, 0, group);
    gProp->propSetInt(p, kOfxParamPropDefault, 0, def);
    gProp->propSetInt(p, kOfxParamPropMin, 0, mn);
    gProp->propSetInt(p, kOfxParamPropMax, 0, mx);
    gProp->propSetInt(p, kOfxParamPropDisplayMin, 0, mn);
    gProp->propSetInt(p, kOfxParamPropDisplayMax, 0, mx);
}

double getDbl(OfxParamSetHandle ps, const char* n, double t) {
    OfxParamHandle h = nullptr; double v = 0.0;
    if (gParam->paramGetHandle(ps, n, &h, nullptr) == kOfxStatOK && h) gParam->paramGetValueAtTime(h, t, &v);
    return v;
}
int getInt(OfxParamSetHandle ps, const char* n, double t) {
    OfxParamHandle h = nullptr; int v = 0;
    if (gParam->paramGetHandle(ps, n, &h, nullptr) == kOfxStatOK && h) gParam->paramGetValueAtTime(h, t, &v);
    return v;
}

OfxStatus onLoad() {
    if (!gHost) return kOfxStatErrMissingHostFeature;
    gProp  = static_cast<const OfxPropertySuiteV1*>(gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1));
    gFx    = static_cast<const OfxImageEffectSuiteV1*>(gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1));
    gParam = static_cast<const OfxParameterSuiteV1*>(gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1));
    return (gProp && gFx && gParam) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
}

OfxStatus onDescribe(OfxImageEffectHandle fx) {
    OfxPropertySetHandle p = nullptr; gFx->getPropertySet(fx, &p);
    gProp->propSetString(p, kOfxPropLabel, 0, "Liquid Warp Pro");
    gProp->propSetString(p, kOfxImageEffectPropGrouping, 0, "BajrangSTORE FX");
    gProp->propSetString(p, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
    gProp->propSetString(p, kOfxImageEffectPropSupportedContexts, 1, kOfxImageEffectContextTransition);
    gProp->propSetString(p, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
    gProp->propSetString(p, kOfxImageEffectPropSupportedPixelDepths, 1, kOfxBitDepthHalf);
    gProp->propSetString(p, kOfxImageEffectPropSupportedPixelDepths, 2, kOfxBitDepthByte);
    gProp->propSetInt(p, kOfxImageEffectPropSupportsTiles, 0, 0);
    gProp->propSetInt(p, kOfxImageEffectPropSupportsMultiResolution, 0, 1);
    gProp->propSetString(p, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
    return kOfxStatOK;
}

OfxStatus onDescribeInContext(OfxImageEffectHandle fx, OfxPropertySetHandle inArgs) {
    char* ctx = nullptr;
    if (inArgs) gProp->propGetString(inArgs, kOfxImageEffectPropContext, 0, &ctx);
    bool isTrans = (ctx && std::strcmp(ctx, kOfxImageEffectContextTransition) == 0);

    OfxPropertySetHandle cp = nullptr;
    if (isTrans) {
        gFx->clipDefine(fx, kOfxImageEffectTransitionSourceFromClipName, &cp);
        gProp->propSetString(cp, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gFx->clipDefine(fx, kOfxImageEffectTransitionSourceToClipName, &cp);
        gProp->propSetString(cp, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
    } else {
        gFx->clipDefine(fx, kOfxImageEffectSimpleSourceClipName, &cp);
        gProp->propSetString(cp, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
    }
    gFx->clipDefine(fx, kOfxImageEffectOutputClipName, &cp);
    gProp->propSetString(cp, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);

    OfxParamSetHandle ps = nullptr; gFx->getParamSet(fx, &ps);
    OfxPropertySetHandle pp = nullptr;

    if (isTrans) {
        gParam->paramDefine(ps, kOfxParamTypeDouble, kOfxImageEffectTransitionParamName, &pp);
        gProp->propSetDouble(pp, kOfxParamPropDefault, 0, 0.0);
        gProp->propSetDouble(pp, kOfxParamPropMin, 0, 0.0);
        gProp->propSetDouble(pp, kOfxParamPropMax, 0, 1.0);
    }

    defineGroup(ps, "GrpMain", "MAIN CONTROLS");
    gParam->paramDefine(ps, kOfxParamTypeChoice, "AEPreset", &pp);
    gProp->propSetString(pp, kOfxPropLabel, 0, "AE Smooth Warp Preset (24)");
    gProp->propSetString(pp, kOfxParamPropParent, 0, "GrpMain");
    const char* presets[25] = {
        "00 - Custom Liquid Warp (Manual Sliders)",
        "01 - AE Smooth Zoom In Warp",
        "02 - AE Smooth Zoom Out Lens Pull",
        "03 - Elastic Zoom Bounce Pop",
        "04 - Hyper-Velocity Punch Zoom",
        "05 - Horizontal Rubber Stretch Whip",
        "06 - Vertical Rubber Stretch Whip",
        "07 - Cross-Axis Squeeze & Pop (H <-> V)",
        "08 - Jelly Elastic Rebound",
        "09 - Smooth Turbulent Displace",
        "10 - Viscous Liquid Melt",
        "11 - Fluid Ripple Dissolve",
        "12 - Organic Glass Edge Bend",
        "13 - Horizontal Sine Wave Whip",
        "14 - Vertical Sine Wave Ripple",
        "15 - Vortex Swirl Twist",
        "16 - 3D Barrel Fisheye Roll",
        "17 - Impact Warp Shake (Bass Hit)",
        "18 - Whip Left + Elastic Recoil",
        "19 - Whip Right + Elastic Recoil",
        "20 - Diagonal Velocity Slide",
        "21 - RGB Prism Warp Split",
        "22 - Anamorphic Streak Zoom",
        "23 - Flash Exposure Warp",
        "24 - Dreamy Halation Melt"
    };
    for (int i = 0; i < 25; ++i) gProp->propSetString(pp, kOfxParamPropChoiceOption, i, presets[i]);
    gProp->propSetInt(pp, kOfxParamPropDefault, 0, isTrans ? 1 : 0);

    addDbl(ps, "GrpMain", "PresetIntensity", "Preset Warp Strength", 1.0, 0.0, 2.0);
    addDbl(ps, "GrpMain", "WarpAmount", "Warp Amount", 0.42, 0.0, 2.5);
    addDbl(ps, "GrpMain", "WarpSpeed", "Warp Speed", 1.0, 0.0, 5.0);
    addDbl(ps, "GrpMain", "WarpScale", "Warp Scale", 1.35, 0.25, 12.0);
    addDbl(ps, "GrpMain", "Fluidity", "Fluidity", 0.80, 0.0, 1.0);
    addDbl(ps, "GrpMain", "Smoothness", "Smoothness", 0.85, 0.0, 1.0);

    defineGroup(ps, "GrpDistort", "DISTORTION");
    addDbl(ps, "GrpDistort", "HorizWarp", "Horizontal Warp", 1.0, -2.5, 2.5);
    addDbl(ps, "GrpDistort", "VertWarp", "Vertical Warp", 1.0, -2.5, 2.5);
    addDbl(ps, "GrpDistort", "Swirl", "Swirl", 0.0, -3.0, 3.0);
    addDbl(ps, "GrpDistort", "Turbulence", "Turbulence", 0.12, 0.0, 1.0);
    addDbl(ps, "GrpDistort", "Displacement", "Displacement", 0.0, -2.0, 2.0);
    addDbl(ps, "GrpDistort", "WaveAmount", "Wave Amount", 0.35, 0.0, 2.0);
    addDbl(ps, "GrpDistort", "ElasticStretch", "Elastic Axis Stretch (-V / +H)", 0.0, -1.0, 1.0);
    addDbl(ps, "GrpDistort", "Elasticity", "Stretch Elasticity", 0.85, 0.0, 1.5);
    addDbl(ps, "GrpDistort", "AutoStretch", "Auto H/V Beat Stretch", 0.0, 0.0, 1.0);
    addDbl(ps, "GrpDistort", "RgbSplit", "RGB Prism Warp Split", 0.0, 0.0, 1.5);

    defineGroup(ps, "GrpAnim", "ANIMATION");
    addDbl(ps, "GrpAnim", "AnimSpeed", "Animation Speed", 1.0, 0.0, 5.0);
    addDbl(ps, "GrpAnim", "Evolution", "Evolution", 0.0, -50.0, 50.0);
    addDbl(ps, "GrpAnim", "Direction", "Direction", 0.0, 0.0, 360.0);
    addDbl(ps, "GrpAnim", "Phase", "Phase", 0.0, -10.0, 10.0);
    addInt(ps, "GrpAnim", "RandomSeed", "Random Seed", 42, 0, 9999);
    addDbl(ps, "GrpAnim", "BeatPulse", "Beat Velocity Pulse", 0.45, 0.0, 2.0);
    addDbl(ps, "GrpAnim", "BeatBpm", "Beat Tempo (BPM)", 120.0, 40.0, 220.0);

    defineGroup(ps, "GrpQuality", "IMAGE QUALITY");
    addDbl(ps, "GrpQuality", "MotionBlur", "Motion Blur", 0.55, 0.0, 2.0);
    addDbl(ps, "GrpQuality", "DetailPreserve", "Detail Preservation", 0.25, 0.0, 1.0);
    addDbl(ps, "GrpQuality", "DreamyBloom", "Dreamy Bloom & Vignette", 0.25, 0.0, 1.0);

    gParam->paramDefine(ps, kOfxParamTypeChoice, "EdgeMode", &pp);
    gProp->propSetString(pp, kOfxPropLabel, 0, "Edge Mode");
    gProp->propSetString(pp, kOfxParamPropParent, 0, "GrpQuality");
    gProp->propSetString(pp, kOfxParamPropChoiceOption, 0, "Clamp");
    gProp->propSetString(pp, kOfxParamPropChoiceOption, 1, "Mirror / Reflect");
    gProp->propSetString(pp, kOfxParamPropChoiceOption, 2, "Wrap / Tile");
    gProp->propSetString(pp, kOfxParamPropChoiceOption, 3, "Transparent Black");
    gProp->propSetInt(pp, kOfxParamPropDefault, 0, 1);

    gParam->paramDefine(ps, kOfxParamTypeChoice, "Quality", &pp);
    gProp->propSetString(pp, kOfxPropLabel, 0, "Quality");
    gProp->propSetString(pp, kOfxParamPropParent, 0, "GrpQuality");
    gProp->propSetString(pp, kOfxParamPropChoiceOption, 0, "Draft (6-Tap Fast Preview)");
    gProp->propSetString(pp, kOfxParamPropChoiceOption, 1, "Balanced (16-Tap Direct3D 11 GPU)");
    gProp->propSetString(pp, kOfxParamPropChoiceOption, 2, "Ultra (32-Tap Zero-Jerk Final)");
    gProp->propSetInt(pp, kOfxParamPropDefault, 0, 1);

    return kOfxStatOK;
}

OfxStatus onRender(OfxImageEffectHandle fx, OfxPropertySetHandle inArgs) {
    double time = 0.0;
    gProp->propGetDouble(inArgs, kOfxPropTime, 0, &time);

    OfxPropertySetHandle fxProps = nullptr;
    gFx->getPropertySet(fx, &fxProps);
    double fps = 24.0;
    char* ctx = nullptr;
    if (fxProps) {
        gProp->propGetDouble(fxProps, kOfxImageEffectPropFrameRate, 0, &fps);
        gProp->propGetString(fxProps, kOfxImageEffectPropContext, 0, &ctx);
    }
    if (!std::isfinite(fps) || fps <= 0.1) fps = 24.0;
    bool isTrans = (ctx && std::strcmp(ctx, kOfxImageEffectContextTransition) == 0);

    OfxImageClipHandle cFrom = nullptr, cTo = nullptr, cOut = nullptr;
    if (isTrans) {
        gFx->clipGetHandle(fx, kOfxImageEffectTransitionSourceFromClipName, &cFrom, nullptr);
        gFx->clipGetHandle(fx, kOfxImageEffectTransitionSourceToClipName, &cTo, nullptr);
    } else {
        gFx->clipGetHandle(fx, kOfxImageEffectSimpleSourceClipName, &cFrom, nullptr);
    }
    gFx->clipGetHandle(fx, kOfxImageEffectOutputClipName, &cOut, nullptr);

    OfxPropertySetHandle iFrom = nullptr, iTo = nullptr, iOut = nullptr;
    gFx->clipGetImage(cFrom, time, nullptr, &iFrom);
    if (isTrans && cTo) gFx->clipGetImage(cTo, time, nullptr, &iTo);
    gFx->clipGetImage(cOut, time, nullptr, &iOut);

    if (!iFrom || !iOut) {
        if (iFrom) gFx->clipReleaseImage(iFrom);
        if (iTo)   gFx->clipReleaseImage(iTo);
        if (iOut)  gFx->clipReleaseImage(iOut);
        return kOfxStatOK;
    }

    auto extractView = [&](OfxPropertySetHandle img) -> lwp::ImageView {
        if (!img) return lwp::ImageView{};
        void* d = nullptr; int b[4] = {0}, rb = 0; char* dep = nullptr;
        gProp->propGetPointer(img, kOfxImagePropData, 0, &d);
        gProp->propGetIntN(img, kOfxImagePropBounds, 4, b);
        gProp->propGetInt(img, kOfxImagePropRowBytes, 0, &rb);
        gProp->propGetString(img, kOfxImagePropPixelDepth, 0, &dep);
        int w = b[2] - b[0], h = b[3] - b[1];
        return lwp::ImageView{d, w, h, rb, getFmt(dep, w, rb)};
    };

    lwp::ImageView svA = extractView(iFrom);
    lwp::ImageView svB = extractView(iTo);
    lwp::ImageView dv  = extractView(iOut);

    if (!svA.isValid() || !dv.isValid() || svA.width != dv.width || svA.height != dv.height) {
        gFx->clipReleaseImage(iFrom);
        if (iTo) gFx->clipReleaseImage(iTo);
        gFx->clipReleaseImage(iOut);
        return kOfxStatErrImageFormat;
    }

    OfxParamSetHandle ps = nullptr;
    gFx->getParamSet(fx, &ps);
    float transProg = isTrans ? static_cast<float>(std::clamp(getDbl(ps, kOfxImageEffectTransitionParamName, time), 0.0, 1.0)) : 0.0f;

    lwp::WarpParams wp{
        dv.width, dv.height, static_cast<float>(time / fps),
        isTrans ? 1 : 0, transProg,
        getInt(ps, "AEPreset", time),
        static_cast<float>(getDbl(ps, "PresetIntensity", time)),
        static_cast<float>(getDbl(ps, "WarpAmount", time)),
        static_cast<float>(getDbl(ps, "WarpSpeed", time)),
        static_cast<float>(getDbl(ps, "WarpScale", time)),
        static_cast<float>(getDbl(ps, "Fluidity", time)),
        static_cast<float>(getDbl(ps, "Smoothness", time)),
        static_cast<float>(getDbl(ps, "HorizWarp", time)),
        static_cast<float>(getDbl(ps, "VertWarp", time)),
        static_cast<float>(getDbl(ps, "Swirl", time)),
        static_cast<float>(getDbl(ps, "Turbulence", time)),
        static_cast<float>(getDbl(ps, "Displacement", time)),
        static_cast<float>(getDbl(ps, "WaveAmount", time)),
        static_cast<float>(getDbl(ps, "ElasticStretch", time)),
        static_cast<float>(getDbl(ps, "Elasticity", time)),
        static_cast<float>(getDbl(ps, "AutoStretch", time)),
        static_cast<float>(getDbl(ps, "RgbSplit", time)),
        static_cast<float>(getDbl(ps, "AnimSpeed", time)),
        static_cast<float>(getDbl(ps, "Evolution", time)),
        static_cast<float>(getDbl(ps, "Direction", time)),
        static_cast<float>(getDbl(ps, "Phase", time)),
        getInt(ps, "RandomSeed", time),
        static_cast<float>(getDbl(ps, "BeatPulse", time)),
        static_cast<float>(getDbl(ps, "BeatBpm", time)),
        static_cast<float>(getDbl(ps, "MotionBlur", time)),
        static_cast<float>(getDbl(ps, "DetailPreserve", time)),
        static_cast<float>(getDbl(ps, "DreamyBloom", time)),
        getInt(ps, "EdgeMode", time),
        getInt(ps, "Quality", time)
    };

    const lwp::ImageView* ptrB = (isTrans && svB.isValid()) ? &svB : nullptr;
    lwp::RenderBackend* metal = getD3D();
    bool ok = (metal != nullptr) && metal->render(svA, ptrB, dv, wp);
    if (!ok) {
        lwp::RenderBackend* cpu = getCpu();
        ok = (cpu != nullptr) && cpu->render(svA, ptrB, dv, wp);
    }

    gFx->clipReleaseImage(iFrom);
    if (iTo) gFx->clipReleaseImage(iTo);
    gFx->clipReleaseImage(iOut);
    return ok ? kOfxStatOK : kOfxStatFailed;
}

void setHost(OfxHost* h) { gHost = h; }

OfxStatus mainEntry(const char* a, const void* h, OfxPropertySetHandle inA, OfxPropertySetHandle) {
    if (std::strcmp(a, kOfxActionLoad) == 0) return onLoad();
    if (std::strcmp(a, kOfxActionUnload) == 0) {
        std::lock_guard<std::mutex> lk(gMtx);
        gD3D.reset();
        gCpu.reset();
        return kOfxStatOK;
    }
    if (std::strcmp(a, kOfxActionDescribe) == 0) return onDescribe(static_cast<OfxImageEffectHandle>(const_cast<void*>(h)));
    if (std::strcmp(a, kOfxImageEffectActionDescribeInContext) == 0) return onDescribeInContext(static_cast<OfxImageEffectHandle>(const_cast<void*>(h)), inA);
    if (std::strcmp(a, kOfxImageEffectActionRender) == 0) return onRender(static_cast<OfxImageEffectHandle>(const_cast<void*>(h)), inA);
    if (std::strcmp(a, kOfxActionCreateInstance) == 0 || std::strcmp(a, kOfxActionDestroyInstance) == 0) return kOfxStatOK;
    return kOfxStatReplyDefault;
}

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "com.bajrangstore.liquidwarppro.ofx", 1, 1, setHost, mainEntry };

} // namespace

OFX_EXPORT int OfxGetNumberOfPlugins(void) { return 1; }
OFX_EXPORT OfxPlugin* OfxGetPlugin(int nth) { return (nth == 0) ? &gPlugin : nullptr; }
