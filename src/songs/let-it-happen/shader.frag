#version 330 core

in vec2 vUv;
out vec4 fragColor;

uniform vec2  uRes;
uniform vec3  uCamPos;
uniform vec3  uCamForward;
uniform vec3  uCamRight;
uniform vec3  uCamDown;
uniform float uTanHalfFov;

uniform vec2  uHome;        // homeX, homeY
uniform vec4  uBall;        // ballX, ballY, ballZ, ballR
uniform vec4  uFlow;        // worldS, rollAngle, time, submerge
uniform vec4  uAudio;       // bass, mid, treble, camPitchEff

uniform int   uVortexCount;
uniform vec4  uVortices[32]; // x, y, invTwoSig2, amp

uniform int   uRippleCount;
uniform vec4  uRippleA[16];  // x, y, rFront, ampLife
uniform vec4  uRippleB[16];  // freq, invTwoPack2, 0, 0

const float kTau = 6.28318530718;
const vec2  kDir = vec2(0.6051, 0.7961);
const vec2  kNorm = vec2(0.7961, -0.6051);
const float kFreq = 36.0;

float hash01(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float valueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash01(i);
    float b = hash01(i + vec2(1.0, 0.0));
    float c = hash01(i + vec2(0.0, 1.0));
    float d = hash01(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y) * 2.0 - 1.0;
}

float warpedTurbulence(float s, float n, float drift) {
    vec2 p = vec2(s, n) * 3.1;
    float w1 = valueNoise(p + vec2(1.7, -2.3 + drift * 0.25));
    float w2 = valueNoise(p + vec2(-4.1 + drift * 0.15, 3.8));
    vec2 wp = p + 0.85 * vec2(w1, w2);
    float base = valueNoise(wp);
    float detail = valueNoise(wp * 2.15 + vec2(5.2, -1.9));
    return base * 0.68 + detail * 0.32;
}

void evalField(vec2 p, out float psi, out float height, out vec2 rippleGrad, out float perspOut) {
    vec2 dT = p - uHome;
    float sTrack = dot(dT, kDir);
    float nTrack = dot(dT, kNorm);
    float persp = max(0.58, 1.0 + 0.17 * sTrack);
    perspOut = persp;

    vec2 dB = p - uBall.xy;
    float rBall2 = dot(dB, dB);
    float rFlow = uBall.w * 1.13;
    float rFlow2 = rFlow * rFlow;
    float nBall = dot(dB, kNorm);
    float submerge = uFlow.w;

    // Asymmetric Currents wake envelope.
    float wakeCoord = sTrack - 0.50 * nTrack;
    float W = smoothstep(-0.14, 0.32, wakeCoord);
    float noseQuiet = smoothstep(-0.18, 0.12, sTrack + 0.25 * abs(nTrack));
    float horizonFade = 1.0 - smoothstep(2.2, 4.4, length(p));
    float mask = W * noseQuiet * horizonFade;

    float turbWake = 0.0;
    if (mask > 0.001) {
        float turbScale = 0.065 + 0.035 * uAudio.x + 0.020 * uAudio.y;
        float depthBoost = 1.0 + 0.45 * smoothstep(0.15, 1.0, sTrack);
        float turb = warpedTurbulence(sTrack + uFlow.x, nTrack, uFlow.z * 0.45);
        turbWake = mask * depthBoost * turbScale * turb;
    }

    float vortexWake = 0.0;
    for (int i = 0; i < 32; ++i) {
        if (i >= uVortexCount) break;
        vec4 v = uVortices[i];
        vec2 dv = p - v.xy;
        float e = dot(dv, dv) * v.z;
        if (e < 6.5) {
            vortexWake += v.w * exp(-e);
        }
    }

    float ripplePsi = 0.0;
    float rippleH = 0.0;
    vec2 rGrad = vec2(0.0);
    for (int i = 0; i < 16; ++i) {
        if (i >= uRippleCount) break;
        vec4 ra = uRippleA[i];
        vec4 rb = uRippleB[i];
        vec2 rd = p - ra.xy;
        float d2 = dot(rd, rd);
        float maxD = ra.z + 0.42;
        if (d2 > maxD * maxD) continue;

        float dist = sqrt(d2) + 1e-5;
        float delta = dist - ra.z;
        if (abs(delta) > 0.42) continue;

        float distFade = 1.0 / (1.0 + 1.6 * dist);
        float packet = exp(-(delta * delta) * rb.y);
        float amp = ra.w * distFade * packet;
        float phase = delta * rb.x;
        float sPh = sin(phase);
        float cPh = cos(phase);

        ripplePsi += amp * 0.032 * sPh;
        rippleH += amp * 0.048 * cPh;
        float dHdr = -amp * 0.048 * rb.x * sPh;
        rGrad += rd * (dHdr / dist);
    }

    float wake = turbWake + vortexWake * horizonFade;
    float pot = (nTrack / persp) - submerge * (nBall / persp) * min(rFlow2 / (rBall2 + 0.0008), 1.4);
    psi = pot + wake + ripplePsi;

    float fade3D = 1.0 - smoothstep(2.2, 4.2, length(p));
    float meniscus = submerge * 0.032 * exp(-rBall2 / (2.0 * rFlow * rFlow));
    float chanDip = -0.010 * exp(-(psi * psi) / (2.0 * 0.03 * 0.03));

    height = fade3D * (0.062 * wake + meniscus + chanDip) + rippleH;
    rippleGrad = rGrad;
}

vec3 shadeWater(vec2 p, float psi, float gradPsi, float tHit, float persp,
                vec2 rippleGrad, float tiltWeight, float grainFade, out float outGlow) {
    float sRel = dot(p - uHome, kDir);
    float distB = length(p - uBall.xy);

    // Band-limited anti-aliased streamline ridges.
    float dPhi = gradPsi * kFreq * kTau;
    float aa = exp(-0.22 * dPhi * dPhi);
    float wave = 0.5 + 0.5 * sin(psi * kFreq * kTau) * aa;
    float ridge = smoothstep(0.30, 0.72, wave);
    float core = smoothstep(0.66, 0.96, wave);

    vec3 col = mix(vec3(8.0, 6.0, 12.0), vec3(206.0, 186.0, 224.0), ridge);
    col = mix(col, vec3(236.0, 224.0, 246.0), core * 0.75);

    if (grainFade > 0.01) {
        float g = (hash01(floor(p * 220.0)) - 0.5) * 12.0 * ridge * grainFade;
        col += vec3(g);
    }

    // Upper-right halftone / violet vignette shadow.
    float corner = 0.62 * p.x - 0.78 * p.y;
    float vigNoise = (hash01(floor(p * 260.0) + vec2(13.0, 29.0)) - 0.5) * 0.24 * grainFade;
    float vig = smoothstep(0.42, 1.18, corner + vigNoise);
    if (vig > 0.001) {
        float violetT = smoothstep(0.0, 0.55, vig) * (1.0 - smoothstep(0.55, 1.0, vig));
        float blackT = smoothstep(0.35, 1.0, vig);
        vec3 violetCol = vec3(112.0, 62.0, 158.0) * (0.35 + 0.65 * ridge);
        col = mix(col, violetCol, violetT * 0.75);
        col = mix(col, vec3(9.0, 7.0, 13.0), blackT);
    }

    // Central red -> pink -> orange -> yellow stream channel.
    float sFlare = dot(p - uBall.xy, kDir);
    float ballFlare = uFlow.w * 0.030 * exp(-((sFlare - 0.06) * (sFlare - 0.06)) / (2.0 * 0.24 * 0.24));
    float chanW = 0.022 + ballFlare + 0.004 * uAudio.x;
    float absPsi = abs(psi);
    float borderW = max(0.005, 1.6 * gradPsi);
    outGlow = 0.0;

    if (absPsi < chanW + borderW) {
        float fillT = 1.0 - smoothstep(chanW - borderW, chanW, absPsi);
        float borderT = 1.0 - smoothstep(chanW, chanW + borderW, absPsi);

        vec3 ch = vec3(232.0, 34.0, 44.0);
        ch = mix(ch, vec3(246.0, 64.0, 126.0), smoothstep(-0.45, -0.05, sRel));
        ch = mix(ch, vec3(242.0, 82.0, 34.0),  smoothstep(0.22, 0.44, sRel));
        ch = mix(ch, vec3(246.0, 146.0, 30.0), smoothstep(0.44, 0.62, sRel));
        ch = mix(ch, vec3(248.0, 198.0, 46.0), smoothstep(0.62, 0.80, sRel));

        col = mix(col, vec3(8.0, 6.0, 12.0), borderT);
        col = mix(col, ch, fillT);
        outGlow = fillT;
    }

    // 3D directional specular sheen on wave crests & circular ripples.
    if (tiltWeight > 0.01) {
        float fade3D = 1.0 - smoothstep(2.2, 4.2, length(p));
        float dWaveDpsi = 0.008 * kFreq * kTau * cos(psi * kFreq * kTau) * fade3D;
        vec2 dh = dWaveDpsi * (kNorm / persp) + rippleGrad;
        vec3 wn = normalize(vec3(-dh * 0.9, 1.0));
        float ndl = max(0.0, dot(wn, vec3(-0.422, -0.382, 0.823)));
        float sheen = pow(ndl, 14.0) * 68.0 * tiltWeight * (1.0 - smoothstep(2.5, 5.2, tHit));
        col += vec3(sheen, sheen * 0.94, sheen * 1.05);
    }

    // Soft 3D cast shadow from the chrome ball onto the water.
    vec3 L = vec3(-0.422, -0.382, 0.823);
    vec3 oc = vec3(p - uBall.xy, -uBall.z);
    float proj = -dot(oc, L);
    if (proj > 0.0) {
        vec3 perp = oc + proj * L;
        float dPerp = length(perp);
        float penumbra = uBall.w * (1.0 + 0.14 * proj);
        if (dPerp < penumbra + 0.05) {
            float sh = (1.0 - smoothstep(uBall.w * 0.78, penumbra + 0.04, dPerp))
                     * smoothstep(0.0, 0.25, distB);
            col *= (1.0 - 0.62 * sh);
        }
    }

    // Atmospheric violet-obsidian horizon fog.
    float fog = smoothstep(3.6, 8.2, tHit);
    col = mix(col, vec3(16.0, 11.0, 24.0), fog);

    return col / 255.0;
}

void main() {
    vec2 ndc = (vUv - 0.5) * vec2(2.0 * uRes.x / uRes.y, 2.0);
    vec2 uv = ndc * uTanHalfFov;
    vec3 D = normalize(uCamForward + uCamRight * uv.x + uCamDown * uv.y);

    // 1. Analytic ray-sphere test against live 3D chrome ball.
    vec3 oc = uCamPos - uBall.xyz;
    float ocLen2 = dot(oc, oc);
    float b = dot(oc, D);
    float perp2 = ocLen2 - b * b;

    float stepUv = (2.0 / max(1.0, uRes.y)) * uTanHalfFov;
    float tApprox = max(0.5, sqrt(ocLen2));
    float aaWorld = 1.35 * tApprox * stepUv;
    float rOuter = uBall.w + aaWorld;
    float rInner = max(0.0, uBall.w - aaWorld);

    float ballCov = 0.0;
    float tSphere = 1e9;
    if (b < 0.0 && perp2 <= rOuter * rOuter) {
        float pDist = sqrt(max(0.0, perp2));
        ballCov = 1.0 - smoothstep(rInner, rOuter, pDist);
        float halfChord = sqrt(max(0.0, uBall.w * uBall.w - perp2));
        tSphere = -b - halfChord;
    }

    // 2. Ray-water intersection in uniform control flow for exact fwidth derivatives.
    float dzSafe = min(D.z, -0.003);
    float tWater = -uCamPos.z / dzSafe;
    vec2 pWater = uCamPos.xy + tWater * D.xy;

    float psi = 0.0;
    float hWater = 0.0;
    vec2 rippleGrad = vec2(0.0);
    float persp = 1.0;
    evalField(pWater, psi, hWater, rippleGrad, persp);

    if (uAudio.w < 1.50 && tWater < 6.5) {
        for (int iter = 0; iter < 4; ++iter) {
            tWater = mix(tWater, (hWater - uCamPos.z) / dzSafe, 0.60);
            pWater = uCamPos.xy + tWater * D.xy;
            evalField(pWater, psi, hWater, rippleGrad, persp);
        }
    }

    float gradPsi = max(length(vec2(dFdx(psi), dFdy(psi))), 1e-5);
    float tiltWeight = smoothstep(1.52, 0.85, uAudio.w);
    float grainFade = (1.0 - smoothstep(2.0, 3.2, tWater)) * (1.0 - smoothstep(1.52, 0.95, uAudio.w));

    vec3 bg;
    if (D.z < -0.003) {
        float dummyGlow = 0.0;
        bg = shadeWater(pWater, psi, gradPsi, tWater, persp, rippleGrad, tiltWeight, grainFade, dummyGlow);
    } else {
        tWater = 1e9;
        float skyT = smoothstep(-0.003, 0.22, D.z);
        bg = mix(vec3(16.0, 11.0, 24.0), vec3(7.0, 5.0, 11.0), skyT) / 255.0;
    }

    // 3. 3D Chrome Sphere with real-time liquid & channel reflections.
    if (ballCov > 0.001 && tSphere < tWater + 0.02) {
        float waterOcclusion = smoothstep(-0.015, 0.015, tWater - tSphere);
        float finalCov = ballCov * waterOcclusion;
        if (finalCov > 0.001) {
            vec3 hit = uCamPos + tSphere * D;
            vec3 N = (hit - uBall.xyz) / uBall.w;

            // Subtle rolling sheen modulation.
            float ns = dot(N.xy, kDir);
            float nn = dot(N.xy, kNorm);
            float cR = cos(uFlow.y);
            float sR = sin(uFlow.y);
            float nsRot = ns * cR - N.z * sR;
            float rollMod = 0.04 * sin(nsRot * 6.0) * cos(nn * 4.5);

            float ndv = max(0.0, -dot(D, N));
            float key = clamp(-0.55 * N.x - 0.55 * N.y + 0.63 * N.z, 0.0, 1.0);
            float env = clamp(0.22 + 0.58 * key + 0.14 * N.z + rollMod, 0.0, 1.0);
            vec3 scol = mix(vec3(16.0, 15.0, 20.0), vec3(168.0, 168.0, 174.0), env) / 255.0;

            vec3 ref = reflect(D, N);
            float fresnel = pow(clamp(1.0 - ndv, 0.0, 1.0), 3.0);

            if (ref.z < -0.02) {
                float tRef = -hit.z / ref.z;
                if (tRef > 0.0 && tRef < 6.0) {
                    vec2 rw = hit.xy + tRef * ref.xy;
                    float rPsi = 0.0, rH = 0.0, rPersp = 1.0, rGlow = 0.0;
                    vec2 rRGrad = vec2(0.0);
                    evalField(rw, rPsi, rH, rRGrad, rPersp);
                    float refGrad = max(0.032, tRef * 0.075);
                    vec3 rCol = shadeWater(rw, rPsi, refGrad, tRef, rPersp, rRGrad, 0.0, 0.0, rGlow);
                    float tiltRef = mix(0.18, 1.0, tiltWeight);
                    float refMix = tiltRef * (0.18 + 0.42 * fresnel + 0.16 * rGlow);
                    scol = mix(scol, rCol, refMix);
                }
            }

            // Two distinct studio highlights.
            vec3 H1 = normalize(vec3(-0.48, -0.06, 0.8752));
            vec3 H2 = normalize(vec3(-0.06, -0.50, 0.8639));
            float d1 = max(0.0, dot(N, H1));
            float d2 = max(0.0, dot(N, H2));
            float sp1 = pow(d1, 40.0) * 1.15 + pow(d1, 8.0) * 0.20;
            float sp2 = pow(d2, 48.0) * 1.05 + pow(d2, 8.0) * 0.16;
            float spec = clamp((sp1 + sp2) * (1.0 + 0.08 * uAudio.z), 0.0, 1.0);
            scol = mix(scol, vec3(252.0, 251.0, 255.0) / 255.0, spec);

            // Pink stream bounce + lavender upper-left rim.
            float pinkSide = smoothstep(-0.15, 0.75, dot(hit.xy - uBall.xy, kDir));
            float rimPink = fresnel * pinkSide * (0.48 + 0.22 * uAudio.x);
            float rimLav = fresnel * (1.0 - pinkSide) * 0.30;
            scol = mix(scol, vec3(232.0, 78.0, 138.0) / 255.0, rimPink);
            scol = mix(scol, vec3(198.0, 184.0, 222.0) / 255.0, rimLav);

            // Velvety chrome micro-grain.
            float sGrain = (hash01(gl_FragCoord.xy + vec2(71.0, 113.0)) - 0.5) * (9.0 / 255.0);
            scol += vec3(sGrain);

            // Subtle dark liquid hug near the water line.
            if (hit.z < 0.04) {
                float lip = 1.0 - smoothstep(-0.01, 0.04, hit.z);
                scol = mix(scol, vec3(14.0, 11.0, 18.0) / 255.0, lip * 0.45);
            }

            bg = mix(bg, clamp(scol, 0.0, 1.0), finalCov);
        }
    }

    fragColor = vec4(bg, 1.0);
}
