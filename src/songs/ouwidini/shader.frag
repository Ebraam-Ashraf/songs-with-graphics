#version 330 core

in vec2 vUv;
out vec4 fragColor;

uniform vec2  uRes;
uniform vec4  uFlow;        // time, drainPhase, imgAspect, hasImg
uniform vec4  uAudio;       // bass, mid, treble, preview
uniform int   uRippleCount;
uniform vec4  uRippleA[16]; // x, y, rFront, ampLife
uniform vec4  uRippleB[16]; // freq, invTwoPack2, 0, 0
uniform sampler2D uImgTex;

const float kTau = 6.28318530718;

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
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec2 rot2(vec2 p, float a) {
    float c = cos(a);
    float s = sin(a);
    return vec2(p.x * c - p.y * s, p.x * s + p.y * c);
}

// Iconic Ouwidini radial spectrum from center orange out to deep indigo border.
vec3 ouwidiniPalette(float d) {
    vec3 c = vec3(0.94, 0.45, 0.06); // center tangerine orange
    c = mix(c, vec3(0.92, 0.87, 0.08), smoothstep(0.04, 0.13, d)); // yellow
    c = mix(c, vec3(0.36, 0.72, 0.14), smoothstep(0.14, 0.25, d)); // lime green
    c = mix(c, vec3(0.08, 0.62, 0.28), smoothstep(0.26, 0.39, d)); // emerald green
    c = mix(c, vec3(0.05, 0.64, 0.50), smoothstep(0.41, 0.54, d)); // teal sea-green
    c = mix(c, vec3(0.04, 0.65, 0.76), smoothstep(0.56, 0.68, d)); // cyan turquoise
    c = mix(c, vec3(0.07, 0.53, 0.86), smoothstep(0.69, 0.80, d)); // sky blue
    c = mix(c, vec3(0.16, 0.33, 0.80), smoothstep(0.81, 0.90, d)); // royal cobalt
    c = mix(c, vec3(0.24, 0.12, 0.62), smoothstep(0.91, 1.02, d)); // indigo-violet
    c = mix(c, vec3(0.19, 0.09, 0.52), smoothstep(1.04, 1.35, d)); // deep outer purple
    return c;
}

void main() {
    vec2 px = vUv * uRes;
    vec2 center = vec2(0.49 * uRes.x, 0.50 * uRes.y);
    float invHalfH = 2.0 / max(1.0, uRes.y);
    vec2 p = (px - center) * invHalfH;

    // 1. Interactive water click/drag ripples radially displacing the liquid.
    vec2 pWarp = p;
    float ripSpec = 0.0;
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

        float distFade = 1.0 / (1.0 + 1.8 * dist);
        float packet = exp(-(delta * delta) * rb.y);
        float amp = ra.w * distFade * packet;
        float phase = delta * rb.x;

        pWarp += (rd / dist) * (0.046 * amp * sin(phase));
        ripSpec += amp * max(0.0, cos(phase)) * 0.48;
    }

    // 2. Gentle drain swirl right near the center eye + subtle watery shimmer.
    float dSqRaw = max(abs(pWarp.x), abs(pWarp.y));
    float swirl = 0.30 * exp(-dSqRaw * 5.2);
    float wobble = 0.005 * sin(pWarp.y * 10.0 + uFlow.x * 1.4) * smoothstep(0.05, 0.4, dSqRaw);
    vec2 pDrain = rot2(pWarp, swirl) + vec2(wobble, -wobble * 0.6);

    float dSq = max(abs(pDrain.x), abs(pDrain.y));
    float dDrain = pow(max(dSq, 0.0), 0.92) + uFlow.y;

    // Inward-flowing pebbled glass texture coordinates.
    float r = length(pDrain) + 1e-4;
    vec2 flowDir = pDrain / r;
    vec2 texCoord = pDrain + flowDir * (uFlow.y * 0.85);
    float pebble1 = valueNoise(texCoord * 52.0);
    float pebble2 = valueNoise(texCoord * 108.0 + vec2(17.3, -9.1));
    float pebble = pebble1 * 0.65 + pebble2 * 0.35;

    // 3. Concentric square grooves draining inward (zero-moire fwidth AA).
    float kBands = 10.5;
    float bandPhase = dDrain * kBands + (pebble - 0.5) * 0.24;
    float fw = max(fwidth(dDrain) * kBands, 0.015);
    float grooveWave = 0.5 + 0.5 * cos(bandPhase * kTau);
    float aa = exp(-0.18 * fw * fw);
    float bandFill = smoothstep(0.22, 0.58, 0.5 + (grooveWave - 0.5) * aa);

    // Subtle 3D wet-glass relief on the pebbled bumps.
    float dp = (dFdx(pebble) + dFdy(pebble)) * 2.5;
    float pebbleShade = 0.64 + 0.58 * pebble + clamp(dp, -0.25, 0.32);

    vec3 baseCol = ouwidiniPalette(dSq);
    vec3 grooveCol = baseCol * 0.13 + vec3(0.015, 0.012, 0.024);
    vec3 litCol = baseCol * pebbleShade + vec3(0.05, 0.05, 0.04) * smoothstep(0.68, 0.96, pebble);
    vec3 bg = mix(grooveCol, litCol, bandFill);

    // Center drain glow + interactive ripple highlights.
    float centerGlow = exp(-dSqRaw * 9.0) * (0.14 + 0.22 * uAudio.x);
    bg += vec3(0.98, 0.56, 0.14) * centerGlow;
    bg += vec3(0.75, 0.92, 1.00) * ripSpec * (0.45 + 0.55 * bandFill);

    // 4. Composite George Wassouf PNG flush to the bottom-right corner on top.
    if (uFlow.w > 0.5) {
        float imgW = uRes.y * uFlow.z;
        float leftX = uRes.x - imgW;
        vec2 imgUv = vec2((px.x - leftX) / imgW, vUv.y);
        vec2 shUv = imgUv + vec2(0.014, -0.008);
        float shAlpha = texture(uImgTex, shUv).a;
        vec4 fg = texture(uImgTex, imgUv);

        if (shUv.x >= 0.0 && shUv.x <= 1.0 && shUv.y >= 0.0 && shUv.y <= 1.0) {
            bg *= (1.0 - 0.42 * shAlpha);
        }
        if (imgUv.x >= 0.0 && imgUv.x <= 1.0 && imgUv.y >= 0.0 && imgUv.y <= 1.0) {
            bg = mix(bg, fg.rgb, fg.a);
        }
    }

    fragColor = vec4(clamp(bg, 0.0, 1.0), 1.0);
}
