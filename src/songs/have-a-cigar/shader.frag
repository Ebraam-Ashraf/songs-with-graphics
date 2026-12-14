#version 330 core

in vec2 vUv;
out vec4 fragColor;

uniform vec2  uRes;
uniform vec4  uImgRect;  // x, y, w, h in pixels
uniform vec4  uWind;     // windX, windPhase, windGust, time
uniform vec4  uAudio;    // bass, mid, treble, hasImg
uniform sampler2D uImgTex;
uniform sampler2D uStateTex; // bottom-up fluid: R=fuel, G=temp, B=smoke, A=burnRate
uniform sampler2D uVelTex;   // bottom-up fluid velocity (texels/sec)

float hash01(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash01(i), hash01(i + vec2(1.0, 0.0)), u.x),
               mix(hash01(i + vec2(0.0, 1.0)), hash01(i + vec2(1.0, 1.0)), u.x), u.y);
}

float fbm2(vec2 p) {
    return 0.65 * vnoise(p) + 0.35 * vnoise(p * 2.17 + vec2(4.7, -6.3));
}

// 1975 daylight Kodak film fire ramp: rich burnt orange -> tangerine -> golden amber.
vec3 daylightFireColor(float T) {
    vec3 c = vec3(0.76, 0.20, 0.03);
    c = mix(c, vec3(0.96, 0.42, 0.06), smoothstep(0.16, 0.56, T));
    c = mix(c, vec3(1.00, 0.66, 0.14), smoothstep(0.54, 0.98, T));
    c = mix(c, vec3(1.00, 0.85, 0.34), smoothstep(0.95, 1.38, T));
    return c;
}

void main() {
    vec2 px = vUv * uRes;
    vec2 imgUv = (px - uImgRect.xy) / max(uImgRect.zw, vec2(1.0));
    vec2 simUv = clamp(vec2(imgUv.x, 1.0 - imgUv.y), 0.0, 1.0);

    // 1. Sample fluid state + velocity and enrich with velocity-advected micro-detail.
    vec4 st0 = texture(uStateTex, simUv);
    vec2 vel = texture(uVelTex, simUv).xy;
    float t = uWind.w;

    float detailA = fbm2(vec2(imgUv.x * 58.0, imgUv.y * 78.0) - vel * 0.015 - vec2(uWind.y * 2.0, -t * 5.8));
    float detailB = fbm2(vec2(imgUv.x * 115.0, imgUv.y * 150.0) - vel * 0.010 + vec2(3.7, t * 8.4));
    vec2 microWarp = vec2(detailA - 0.5, detailB - 0.5) * 0.0055 * smoothstep(0.01, 0.25, st0.g + st0.b);
    vec4 st = texture(uStateTex, clamp(simUv + microWarp, 0.0, 1.0));

    // Temperature gradient for subtle upward heat-shimmer refraction.
    vec2 eps = vec2(1.0 / 288.0, 1.0 / 384.0);
    float tL = texture(uStateTex, clamp(simUv - vec2(eps.x, 0.0), 0.0, 1.0)).g;
    float tR = texture(uStateTex, clamp(simUv + vec2(eps.x, 0.0), 0.0, 1.0)).g;
    float tB = texture(uStateTex, clamp(simUv - vec2(0.0, eps.y), 0.0, 1.0)).g;
    float tT = texture(uStateTex, clamp(simUv + vec2(0.0, eps.y), 0.0, 1.0)).g;
    vec2 gradT = vec2(tR - tL, tT - tB);

    // Wide 5-tap glow for warm flickering firelight spill onto the suit.
    float glow = st.g;
    glow += texture(uStateTex, clamp(simUv + vec2( 0.022,  0.000), 0.0, 1.0)).g;
    glow += texture(uStateTex, clamp(simUv + vec2(-0.022,  0.000), 0.0, 1.0)).g;
    glow += texture(uStateTex, clamp(simUv + vec2( 0.000,  0.022), 0.0, 1.0)).g;
    glow += texture(uStateTex, clamp(simUv + vec2( 0.000, -0.022), 0.0, 1.0)).g;
    glow *= 0.20;

    // 2. Sample photograph + ambient widescreen backdrop in uniform control flow.
    vec3 photo = vec3(0.06);
    vec3 amb = vec3(0.04);
    if (uAudio.w > 0.5) {
        vec2 haze = gradT * 0.0045 + vec2(detailB - 0.5, detailA - 0.5) * 0.0018 * smoothstep(0.05, 0.45, st.g + st.b);
        vec2 hazedUv = clamp(imgUv + haze, 0.0, 1.0);
        photo = texture(uImgTex, hazedUv).rgb;

        vec2 bgUv = clamp(vUv, 0.0, 1.0);
        vec3 b0 = texture(uImgTex, clamp(bgUv + vec2(-0.025, -0.025), 0.0, 1.0)).rgb;
        vec3 b1 = texture(uImgTex, clamp(bgUv + vec2( 0.025, -0.025), 0.0, 1.0)).rgb;
        vec3 b2 = texture(uImgTex, clamp(bgUv + vec2(-0.025,  0.025), 0.0, 1.0)).rgb;
        vec3 b3 = texture(uImgTex, clamp(bgUv + vec2( 0.025,  0.025), 0.0, 1.0)).rgb;
        amb = (b0 + b1 + b2 + b3) * 0.25 * 0.24;
        amb *= 1.0 - 0.45 * smoothstep(0.25, 0.95, abs(vUv.x - 0.5) * 2.0);
        amb += vec3(0.08, 0.03, 0.01) * smoothstep(0.55, 0.98, vUv.x) * (0.6 + 0.4 * uAudio.x);
    }

    bool insidePoster = (imgUv.x >= 0.0 && imgUv.x <= 1.0 && imgUv.y >= 0.0 && imgUv.y <= 1.0);
    vec3 col = amb;

    if (insidePoster) {
        col = photo;
        float luma = dot(col, vec3(0.299, 0.587, 0.114));

        // Subtle warm orange light spill reflected onto darker suit & shadows.
        float darkMask = 1.0 - smoothstep(0.18, 0.65, luma);
        col += vec3(0.95, 0.42, 0.09) * glow * darkMask * 0.34;

        // Subtle sunlit warm-ash smoke wisps where smoke persists after flame cools.
        float coolMask = 1.0 - smoothstep(0.14, 0.48, st.g);
        float smokeAlpha = smoothstep(0.06, 0.52, st.b) * coolMask * (0.14 + 0.12 * detailA);
        col = mix(col, vec3(0.42, 0.39, 0.36), clamp(smokeAlpha, 0.0, 0.24));

        // Crispened flame temperature with internal filament & lacy edge modulation.
        float T = st.g * 1.05 + st.a * 0.22;
        float filament = mix(0.74, 1.22, detailB) * mix(0.82, 1.18, detailA);
        T *= mix(0.85 + 0.28 * detailB, filament, 1.0 - smoothstep(0.25, 0.92, T));

        // Physically-based absorption + emission (translucent rich orange in bright daylight!).
        float density = smoothstep(0.05, 0.86, T);
        float trans = exp(-2.05 * pow(density, 1.20));
        vec3 fCol = daylightFireColor(T);
        col = col * trans + fCol * (1.0 - trans);
        col += fCol * smoothstep(0.75, 1.30, T) * darkMask * 0.16;

        // Sparse glowing embers carried downwind within the fluid plume.
        float plumeMask = smoothstep(0.04, 0.22, st.g + st.b * 0.85);
        if (plumeMask > 0.01) {
            vec2 eGrid = vec2(imgUv.x * 165.0 - uWind.y * 9.0, imgUv.y * 220.0 + t * 14.0);
            vec2 eCell = floor(eGrid);
            vec2 eLoc = fract(eGrid) - 0.5;
            float eRnd = hash01(eCell + vec2(17.3, 9.1));
            if (eRnd > 0.986) {
                float spark = smoothstep(0.26, 0.04, length(eLoc)) * plumeMask * ((eRnd - 0.986) / 0.014);
                col += vec3(1.0, 0.62, 0.18) * spark * 0.85;
            }
        }

        // Subtle 1975 35mm analog film grain matching the photograph.
        float grain = (hash01(px + vec2(floor(t * 24.0) * 19.0, 29.0)) - 0.5) * 0.022;
        col += vec3(grain);
    } else {
        float dxEdge = max(-imgUv.x, imgUv.x - 1.0);
        float dyEdge = max(-imgUv.y, imgUv.y - 1.0);
        float edgeDist = max(dxEdge, dyEdge);
        float frameShadow = 1.0 - 0.65 * exp(-edgeDist * 45.0);
        col *= frameShadow;
    }

    fragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
