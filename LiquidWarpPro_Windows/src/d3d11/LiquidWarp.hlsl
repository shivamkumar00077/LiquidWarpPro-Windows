cbuffer WarpUniforms : register(b0) {
    int width;
    int height;
    float timeSec;
    int isTransition;

    float transProgress;
    int aePreset;
    float presetIntensity;
    float warpAmount;

    float warpSpeed;
    float warpScale;
    float fluidity;
    float smoothness;

    float horizWarp;
    float vertWarp;
    float swirl;
    float turbulence;

    float displacement;
    float waveAmount;
    float elasticStretch;
    float elasticity;

    float autoStretch;
    float rgbSplit;
    float animSpeed;
    float evolution;

    float directionDeg;
    float phase;
    int randomSeed;
    float beatPulse;

    float beatBpm;
    float motionBlur;
    float detailPreserve;
    float dreamyBloom;

    int edgeMode;
    int quality;
    int pad0;
    int pad1;
};

Texture2D<float4> inTexA : register(t0);
Texture2D<float4> inTexB : register(t1);
RWTexture2D<float4> outTex : register(u0);
SamplerState linSamp : register(s0);

float2 hash22(float2 p, int seed) {
    float s = float(seed) * 17.13f;
    p = float2(dot(p, float2(127.1f, 311.7f)) + s, dot(p, float2(269.5f, 183.3f)) - s);
    return -1.0f + 2.0f * frac(sin(p) * 43758.5453123f);
}

float gradNoise(float2 p, int seed) {
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
    float a = dot(hash22(i + float2(0.0f, 0.0f), seed), f - float2(0.0f, 0.0f));
    float b = dot(hash22(i + float2(1.0f, 0.0f), seed), f - float2(1.0f, 0.0f));
    float c = dot(hash22(i + float2(0.0f, 1.0f), seed), f - float2(0.0f, 1.0f));
    float d = dot(hash22(i + float2(1.0f, 1.0f), seed), f - float2(1.0f, 1.0f));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

float cutVelocityCurve(float prog) {
    float s = sin(clamp(prog, 0.0f, 1.0f) * 3.14159265f);
    return s * s * s;
}

float signedCutSweep(float prog, float elast) {
    float x = clamp(prog, 0.0f, 1.0f);
    if (x < 0.5f) return pow(x * 2.0f, 4.0f);
    float u = (x - 0.5f) * 2.0f;
    return -(pow(1.0f - u, 4.0f) - exp(-u * 6.0f) * sin(u * 14.0f) * 0.14f * elast);
}

float2 computeWarpedUV(float2 uv, float t, float prog, float aspect, out float flashBoost) {
    flashBoost = 0.0f;
    float evol = t * warpSpeed * animSpeed + evolution + phase;
    float radDir = directionDeg * 0.0174532925f;
    float2 flowDir = float2(cos(radDir), sin(radDir));
    float2 c = float2((uv.x - 0.5f) * aspect, uv.y - 0.5f);
    float r = length(c);

    if (aePreset > 0) {
        int pr = aePreset;
        float inten = presetIntensity;
        float cyc = (isTransition == 1) ? prog : frac(t * animSpeed);
        float bell = cutVelocityCurve(cyc) * inten;
        float sweep = signedCutSweep(cyc, elasticity) * inten;

        if (pr == 1) {
            float z = (cyc < 0.5f) ? lerp(1.0f, 2.35f, pow(cyc * 2.0f, 3.5f)) : lerp(0.42f, 1.0f, 1.0f - pow(1.0f - (cyc - 0.5f) * 2.0f, 4.0f));
            c /= max(0.15f, lerp(1.0f, z, inten)) * (1.0f + bell * 0.35f * r * r);
        } else if (pr == 2) {
            float z = (cyc < 0.5f) ? lerp(1.0f, 0.42f, pow(cyc * 2.0f, 3.5f)) : lerp(2.35f, 1.0f, 1.0f - pow(1.0f - (cyc - 0.5f) * 2.0f, 4.0f));
            c = (c / max(0.15f, lerp(1.0f, z, inten))) * (1.0f + bell * 0.25f * r * r);
        } else if (pr == 3) {
            c /= max(0.2f, 1.0f + bell * 0.85f + sweep * 0.45f);
        } else if (pr == 4) {
            c /= (1.0f + bell * 1.45f) * (1.0f + bell * 0.45f * r * r);
        } else if (pr == 5) {
            float sx = exp2(bell * 1.35f); c.x = (c.x / sx) + sweep * 0.55f * aspect; c.y *= sx * 0.85f + 0.15f;
        } else if (pr == 6) {
            float sy = exp2(bell * 1.35f); c.y = (c.y / sy) + sweep * 0.55f; c.x *= sy * 0.85f + 0.15f;
        } else if (pr == 7) {
            float s = exp2(sweep * 1.15f); c.x /= s; c.y *= s;
        } else if (pr == 8) {
            c.x += sin(uv.y * 9.42f + evol * 8.0f) * 0.06f * bell * aspect;
            c.y += cos(uv.x * 9.42f - evol * 8.0f) * 0.06f * bell;
            c /= (1.0f + bell * 0.28f);
        } else if (pr == 9) {
            c += float2(gradNoise(c * 2.2f + float2(evol, 0.0f), randomSeed), gradNoise(c * 2.2f + float2(0.0f, evol), randomSeed + 19)) * (0.26f * bell);
        } else if (pr == 10) {
            float nx = gradNoise(c * 1.4f + float2(0.0f, evol * 0.7f), randomSeed);
            c.y -= (abs(nx) * 0.32f + 0.12f) * bell; c.x += nx * 0.14f * bell;
        } else if (pr == 11) {
            float rip = sin(r * 18.0f - cyc * 12.56f) * exp(-r * 1.8f);
            c += normalize(c + 1e-4f) * (rip * 0.14f * bell);
        } else if (pr == 12) {
            c = c / (1.0f + bell * 0.55f * r * r) + float2(sin(uv.y * 3.14159f) * 0.12f * sweep * aspect, 0.0f);
        } else if (pr == 13) {
            c.x += sin(uv.y * 6.28318f + cyc * 6.28318f) * 0.18f * bell * aspect + sweep * 0.45f * aspect;
        } else if (pr == 14) {
            c.y += sin(uv.x * 6.28318f + cyc * 6.28318f) * 0.18f * bell + sweep * 0.45f;
        } else if (pr == 15) {
            float ang = sweep * 2.6f * exp(-r * 1.4f); float cs = cos(ang), sn = sin(ang);
            c = float2(c.x * cs - c.y * sn, c.x * sn + c.y * cs) / (1.0f + bell * 0.35f);
        } else if (pr == 16) {
            float ang = sweep * 0.55f; float cs = cos(ang), sn = sin(ang);
            c = float2(c.x * cs - c.y * sn, c.x * sn + c.y * cs) / (1.0f + bell * 0.65f * r * r);
        } else if (pr == 17) {
            c = (c + float2(sin(cyc * 38.0f) * 0.06f * bell * aspect, cos(cyc * 31.0f) * 0.05f * bell)) / (1.0f + bell * 0.32f);
        } else if (pr == 18) {
            c.x = (c.x + sweep * 0.85f * aspect) / exp2(bell * 0.55f);
        } else if (pr == 19) {
            c.x = (c.x - sweep * 0.85f * aspect) / exp2(bell * 0.55f);
        } else if (pr == 20) {
            c = (c + float2(sweep * 0.65f * aspect, -sweep * 0.65f)) / (1.0f + bell * 0.25f);
        } else if (pr == 21) {
            c /= (1.0f + bell * 0.45f * (1.0f + r * r));
        } else if (pr == 22) {
            c.x /= exp2(bell * 1.15f); c.y /= (1.0f + bell * 0.25f);
        } else if (pr == 23) {
            c /= (1.0f + bell * 0.42f); flashBoost = bell * 0.85f;
        } else {
            float nx = gradNoise(c * 1.8f + evol, randomSeed);
            c = (c + float2(nx, -nx) * (0.14f * bell)) / (1.0f + bell * 0.22f);
            flashBoost = bell * 0.35f;
        }
        return float2(c.x / aspect + 0.5f, c.y + 0.5f);
    }

    float bFreq = max(10.0f, beatBpm) / 60.0f;
    float bPhase = frac(t * bFreq + phase);
    float springWave = exp(-bPhase * lerp(6.5f, 2.8f, clamp(elasticity, 0.0f, 1.5f) / 1.5f))
                     * cos(bPhase * lerp(8.0f, 18.0f, clamp(elasticity, 0.0f, 1.5f) / 1.5f));
    float altSign = (fmod(floor(t * bFreq + phase), 2.0f) < 0.5f) ? 1.0f : -1.0f;
    float autoS = autoStretch * altSign * (0.45f * springWave + 0.25f * sin(t * bFreq * 3.14159265f));
    float manualS = elasticStretch * (1.0f + 0.35f * elasticity * sin(evol * 7.5f) * exp(-frac(evol) * 2.5f));
    float stretchScaleX = exp2(clamp(manualS + autoS, -1.25f, 1.25f) * 0.85f);
    c.x /= stretchScaleX; c.y *= stretchScaleX;
    r = length(c);

    float pulseEnv = exp(-bPhase * 5.2f) * sin(min(1.0f, bPhase * 12.0f) * 1.5707963f);
    c /= (1.0f + beatPulse * 0.14f * pulseEnv) * (1.0f + beatPulse * 0.18f * pulseEnv * r * r);

    float effScale = max(0.25f, warpScale * lerp(1.35f, 0.55f, clamp(smoothness, 0.0f, 1.0f)));
    float2 stCoord = c * effScale - flowDir * (evol * 0.35f);
    int octaves = (quality == 0) ? 2 : ((quality == 1) ? 3 : 4);
    float amp = 0.65f, freq = 1.0f;
    float2 disp = float2(0.0f, 0.0f), warpCarry = float2(0.0f, 0.0f);
    [loop] for (int i = 0; i < octaves; ++i) {
        float2 q = stCoord * freq + warpCarry * (fluidity * 1.45f) + float2(evol * 0.28f, -evol * 0.22f);
        float nx = gradNoise(q + float2(0.0f, evol * 0.15f), randomSeed + i * 31);
        float ny = gradNoise(q + float2(4.7f, 1.9f - evol * 0.15f), randomSeed + i * 31 + 17);
        float2 nVec = float2(nx, ny);
        float2 turbVec = float2(abs(nx) * 2.0f - 0.5f, abs(ny) * 2.0f - 0.5f);
        float2 layer = lerp(nVec, turbVec, clamp(turbulence, 0.0f, 1.0f));
        disp += layer * amp;
        warpCarry = lerp(warpCarry, layer, clamp(fluidity, 0.0f, 1.0f));
        freq *= lerp(2.05f, 1.55f, clamp(smoothness, 0.0f, 1.0f));
        amp *= lerp(0.52f, 0.26f, clamp(smoothness, 0.0f, 1.0f));
    }

    float wavePhase = evol * 2.8f + phase * 6.2831853f;
    float2 waveVec = float2(sin(uv.y * 3.14159265f * max(0.5f, warpScale) + wavePhase), cos(uv.x * 3.14159265f * max(0.5f, warpScale) - wavePhase * 0.85f)) * (waveAmount * 0.055f);
    float swAng = swirl * 2.2f * exp(-r * 2.0f); float cs = cos(swAng), sn = sin(swAng);
    float marginZoom = 1.0f + clamp(warpAmount * 0.05f + waveAmount * 0.03f, 0.0f, 0.12f);
    float2 swirled = float2(c.x * cs - c.y * sn, c.x * sn + c.y * cs) / marginZoom;
    return float2(swirled.x / aspect + 0.5f, swirled.y + 0.5f) + (disp * (warpAmount * 0.16f) + waveVec) * float2(horizWarp / aspect, vertWarp) + float2(flowDir.x / aspect, flowDir.y) * (displacement * 0.22f);
}

float2 applyEdgeUV(float2 uv, int eMode, out bool valid) {
    valid = true;
    if (eMode == 0) return clamp(uv, 0.0f, 1.0f);
    if (eMode == 1) { float2 t = fmod(abs(uv), 2.0f); return (t > 1.0f) ? (2.0f - t) : t; }
    if (eMode == 2) return frac(uv);
    if (uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f) valid = false;
    return clamp(uv, 0.0f, 1.0f);
}

float4 sampleSplit(Texture2D<float4> tex, float2 uv, int eMode, float splitAmt) {
    bool v = true;
    if (splitAmt <= 0.0001f) {
        float2 euv = applyEdgeUV(uv, eMode, v);
        return v ? tex.SampleLevel(linSamp, euv, 0) : float4(0, 0, 0, 0);
    }
    float2 rad = (uv - 0.5f) * splitAmt;
    bool vR = true, vG = true, vB = true;
    float4 cR = vR ? tex.SampleLevel(linSamp, applyEdgeUV(uv + rad, eMode, vR), 0) : float4(0,0,0,0);
    float4 cG = vG ? tex.SampleLevel(linSamp, applyEdgeUV(uv, eMode, vG), 0) : float4(0,0,0,0);
    float4 cB = vB ? tex.SampleLevel(linSamp, applyEdgeUV(uv - rad, eMode, vB), 0) : float4(0,0,0,0);
    return float4(cR.r, cG.g, cB.b, max(cG.a, max(cR.a, cB.a)));
}

[numthreads(16, 16, 1)]
void CSMain(uint3 gid : SV_DispatchThreadID) {
    if (gid.x >= uint(width) || gid.y >= uint(height)) return;
    float2 res = float2(width, height);
    float2 baseUV = (float2(gid.xy) + 0.5f) / res;
    float aspect = res.x / max(1.0f, res.y);

    int blurSamples = (motionBlur <= 0.001f) ? 1 : ((quality == 0) ? 6 : ((quality == 1) ? 16 : 32));
    float shutterSpan = 0.036f * clamp(motionBlur, 0.0f, 2.0f);

    float4 accum = float4(0, 0, 0, 0);
    float wSum = 0.0f, flashSum = 0.0f;

    [loop] for (int i = 0; i < blurSamples; ++i) {
        float fracVal = (blurSamples == 1) ? 0.0f : (float(i) / float(blurSamples - 1) - 0.5f);
        float wt = exp(-2.0f * fracVal * fracVal);
        float sampleT = timeSec + fracVal * shutterSpan;
        float sampleProg = clamp(transProgress + fracVal * (shutterSpan * 0.85f), 0.0f, 1.0f);

        float flashBoost = 0.0f;
        float2 warpedUV = computeWarpedUV(baseUV, sampleT, sampleProg, aspect, flashBoost);

        float split = rgbSplit * 0.035f;
        if (aePreset == 21) {
            float cyc = (isTransition == 1) ? sampleProg : frac(sampleT * animSpeed);
            split += cutVelocityCurve(cyc) * presetIntensity * 0.045f;
        }

        float4 colA = sampleSplit(inTexA, warpedUV, edgeMode, split);
        float4 col = colA;
        if (isTransition == 1) {
            float progB = clamp(1.0f - sampleProg, 0.0f, 1.0f);
            float flashB = 0.0f;
            float2 wUV_B = computeWarpedUV(baseUV, sampleT, progB, aspect, flashB);
            int pr = aePreset;
            bool isDir = (pr == 5 || pr == 6 || pr == 7 || pr == 12 || pr == 13 || pr == 14 || pr == 15 || pr == 16 || pr == 18 || pr == 19 || pr == 20);
            float2 fUV_B = isDir ? (baseUV - (wUV_B - baseUV)) : wUV_B;
            float4 colB = sampleSplit(inTexB, fUV_B, edgeMode, split);
            float bl = smoothstep(0.42f, 0.58f, sampleProg);
            col = lerp(colA, colB, bl);
            flashBoost = lerp(flashBoost, flashB, bl);
        }

        accum += col * wt;
        flashSum += flashBoost * wt;
        wSum += wt;
    }

    float invW = 1.0f / max(0.0001f, wSum);
    float4 result = accum * invW;
    result.rgb += float3(flashSum * invW, flashSum * invW, flashSum * invW);

    if (dreamyBloom > 0.001f) {
        float2 vigUV = (baseUV - 0.5f) * 1.35f;
        float vig = 1.0f - clamp(dot(vigUV, vigUV) * (dreamyBloom * 0.35f), 0.0f, 0.45f);
        result.rgb *= vig;
    }

    outTex[gid.xy] = result;
}
