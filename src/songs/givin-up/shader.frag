#version 330 core

in vec2 vUv;
out vec4 fragColor;

uniform vec2  uRes;
uniform vec3  uCamPos;
uniform vec3  uCamFwd;
uniform vec3  uCamRight;
uniform vec3  uCamUp;
uniform float uTanHalfFov;
uniform vec3  uObjPos;
uniform vec3  uObjRot;     // pitch, yaw, roll
uniform vec4  uTime;       // time, stepped12, glitchAmt, glitchSeed
uniform vec4  uAudio;      // bass, mid, treble, level
uniform vec4  uStyle;      // sweepPhase, sweepStyleId, orbitReveal, spiderSense
uniform int   uPulseCount;
uniform vec4  uPulseA[4];  // x, y, z, ageNorm
uniform vec4  uPulseB[4];  // styleId, intensity, 0, 0

mat2 rot2(float a) {
    float c = cos(a), s = sin(a);
    return mat2(c, -s, s, c);
}

float hash11(float p) {
    p = fract(p * 0.1031);
    p *= p + 33.33;
    p *= p + p;
    return fract(p);
}

float hash21(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float vnoise2(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash21(i), hash21(i + vec2(1.0, 0.0)), u.x),
               mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), u.x), u.y);
}

float smin(float a, float b, float k) {
    float h = clamp(0.5 + 0.5 * (b - a) / max(k, 1e-4), 0.0, 1.0);
    return mix(b, a, h) - k * h * (1.0 - h);
}

vec3 toLocal(vec3 p) {
    p.xy = rot2(-uObjRot.z) * p.xy;
    p.xz = rot2(-uObjRot.y) * p.xz;
    p.yz = rot2(-uObjRot.x) * p.yz;
    return p;
}

vec3 toLocalVec(vec3 p) {
    return toLocal(p - uObjPos);
}

// Beveled tapered 3D capsule: crisp comic ridges + sleek tapering tips.
float sdTaperSeg(vec3 p, vec3 a, vec3 b, float rA, float rB) {
    vec3 pa = p - a;
    vec3 ba = b - a;
    float ba2 = max(dot(ba, ba), 1e-6);
    float h = clamp(dot(pa, ba) / ba2, 0.0, 1.0);
    vec3 d = pa - ba * h;
    float r = mix(rA, rB, h);
    float dRound = length(d) - r;
    // Slight faceted diamond bevel so highlights pop along the spider ridges.
    float dBevel = (abs(d.x) * 0.58 + abs(d.y) * 0.45 + abs(d.z) * 0.85) - r * 0.92;
    return mix(dRound, dBevel, 0.34);
}

// Tapered ellipsoid body core.
float sdTorsoBlob(vec3 p, vec3 c, vec3 rad) {
    vec3 q = (p - c) / rad;
    float k0 = length(q);
    float k1 = length(q / rad);
    return k0 * (k0 - 1.0) / max(k1, 1e-5);
}

// 12 FPS choppy horizontal glitch slice offset.
vec3 applyGlitchShear(vec3 p) {
    float g = uTime.z;
    if (g <= 0.015) return p;
    float band = floor(p.y * 19.0 + uTime.w * 1.7);
    float rnd = hash11(band + uTime.w * 7.3);
    if (rnd > 0.72) {
        float shift = (rnd - 0.84) * 0.28 * g;
        p.x += shift;
        p.z += (hash11(band * 2.1 + uTime.w) - 0.5) * 0.06 * g;
    }
    return p;
}

// Sculpted 3D Across the Spider-Verse emblem SDF.
float sdSpider3D(vec3 p) {
    p = applyGlitchShear(p);

    // Subtle organic asymmetry on legs for hand-inked character.
    float handSkew = 0.012 * sin(p.y * 5.0 + 0.7) * sign(p.x);
    vec3 q = vec3(abs(p.x + handSkew * 0.35), p.y, p.z);

    // Core cephalothorax + upper fangs + sleek tapered abdomen.
    float head = sdTorsoBlob(p, vec3(0.0, 0.08, 0.03), vec3(0.085, 0.125, 0.095));
    float fang = sdTaperSeg(q, vec3(0.048, 0.14, 0.04), vec3(0.022, 0.30, 0.01), 0.026, 0.005);
    float abd  = sdTaperSeg(p, vec3(0.0, -0.02, 0.03), vec3(0.0, -0.35, -0.01), 0.105, 0.012);
    float body = smin(head, abd, 0.045);
    body = smin(body, fang, 0.022);

    // Leg 1: Inner upper sharp V-leg rising high.
    float l1a = sdTaperSeg(q, vec3(0.055, 0.08, 0.03), vec3(0.285, 0.25, 0.08), 0.042, 0.038);
    float l1b = sdTaperSeg(q, vec3(0.285, 0.25, 0.08), vec3(0.155, 0.84, -0.03), 0.038, 0.006);
    float leg1 = min(l1a, l1b);

    // Leg 2: Outer upper sweeping crescent flank.
    float l2a = sdTaperSeg(q, vec3(0.075, 0.03, -0.01), vec3(0.435, 0.17, 0.02), 0.038, 0.042);
    float l2b = sdTaperSeg(q, vec3(0.435, 0.17, 0.02), vec3(0.405, 0.50, -0.02), 0.042, 0.026);
    float l2c = sdTaperSeg(q, vec3(0.405, 0.50, -0.02), vec3(0.275, 0.78, -0.05), 0.026, 0.006);
    float leg2 = min(l2a, min(l2b, l2c));

    // Leg 3: Inner lower long angular spider leg.
    float l3a = sdTaperSeg(q, vec3(0.065, -0.05, 0.03), vec3(0.355, -0.15, 0.08), 0.044, 0.044);
    float l3b = sdTaperSeg(q, vec3(0.355, -0.15, 0.08), vec3(0.305, -0.49, 0.03), 0.044, 0.028);
    float l3c = sdTaperSeg(q, vec3(0.305, -0.49, 0.03), vec3(0.165, -0.87, -0.04), 0.028, 0.006);
    float leg3 = min(l3a, min(l3b, l3c));

    // Leg 4: Outer lower sweeping crescent leg.
    float l4a = sdTaperSeg(q, vec3(0.080, -0.09, -0.02), vec3(0.505, -0.10, -0.01), 0.038, 0.042);
    float l4b = sdTaperSeg(q, vec3(0.505, -0.10, -0.01), vec3(0.450, -0.46, -0.03), 0.042, 0.026);
    float l4c = sdTaperSeg(q, vec3(0.450, -0.46, -0.03), vec3(0.305, -0.81, -0.06), 0.026, 0.006);
    float leg4 = min(l4a, min(l4b, l4c));

    float legs = min(min(leg1, leg2), min(leg3, leg4));
    float d = smin(body, legs, 0.028);
    return d / 1.15;
}

vec3 calcNormal(vec3 p) {
    vec2 e = vec2(0.0022, -0.0022);
    return normalize(
        e.xyy * sdSpider3D(p + e.xyy) +
        e.yyx * sdSpider3D(p + e.yyx) +
        e.yxy * sdSpider3D(p + e.yxy) +
        e.xxx * sdSpider3D(p + e.xxx)
    );
}

float sdSeg2DTaper(vec2 p, vec2 a, vec2 b, float rA, float rB) {
    vec2 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
    return length(pa - ba * h) - mix(rA, rB, h);
}

// Fast 2D spider silhouette distance matching the tapered 3D legs for CMYK echoes.
float spiderEcho2D(vec2 uv) {
    vec2 q = vec2(abs(uv.x), uv.y);
    float dBody = sdSeg2DTaper(q, vec2(0.0, 0.14), vec2(0.0, -0.35), 0.085, 0.010);
    float d1 = min(sdSeg2DTaper(q, vec2(0.055, 0.08), vec2(0.285, 0.25), 0.038, 0.034),
                   sdSeg2DTaper(q, vec2(0.285, 0.25), vec2(0.155, 0.84), 0.034, 0.005));
    float d2 = min(sdSeg2DTaper(q, vec2(0.435, 0.17), vec2(0.405, 0.50), 0.036, 0.022),
                   sdSeg2DTaper(q, vec2(0.405, 0.50), vec2(0.275, 0.78), 0.022, 0.005));
    float d3 = min(sdSeg2DTaper(q, vec2(0.355, -0.15), vec2(0.305, -0.49), 0.038, 0.024),
                   sdSeg2DTaper(q, vec2(0.305, -0.49), vec2(0.165, -0.87), 0.024, 0.005));
    float d4 = min(sdSeg2DTaper(q, vec2(0.505, -0.10), vec2(0.450, -0.46), 0.036, 0.022),
                   sdSeg2DTaper(q, vec2(0.450, -0.46), vec2(0.305, -0.81), 0.022, 0.005));
    return min(dBody, min(min(d1, d2), min(d3, d4)));
}

// Spider-Verse palette gradient matching the album cover's asymmetric graffiti burst.
vec3 coverNeonPalette(vec3 p) {
    float leftRight = smoothstep(-0.18, 0.18, p.x);
    float vert = p.y * 1.45 + 0.35 * sin(p.x * 6.0) + 0.18 * uTime.x;

    // Left flank: Hot Magenta, Neon Red-Orange, Electric Violet
    vec3 cL = mix(vec3(1.00, 0.06, 0.58), vec3(1.00, 0.18, 0.12), 0.5 + 0.5 * sin(vert * 3.1));
    cL = mix(cL, vec3(0.58, 0.16, 1.00), smoothstep(0.35, 0.95, sin(vert * 2.2 + 1.4)));

    // Right flank: Electric Cyan, Acid Green, Solar Yellow, Magenta
    vec3 cR = mix(vec3(0.02, 0.94, 1.00), vec3(0.26, 1.00, 0.18), 0.5 + 0.5 * sin(vert * 3.5 + 0.8));
    cR = mix(cR, vec3(1.00, 0.88, 0.06), smoothstep(0.45, 0.98, cos(vert * 2.6 - 0.5)));
    cR = mix(cR, vec3(1.00, 0.08, 0.64), smoothstep(0.55, 0.98, sin(p.y * 5.2 - 1.1)));

    return mix(cL, cR, leftRight);
}

// Crisp rotated Ben-Day halftone dot mask.
float benDayMask(vec2 uv, float freq, float fill) {
    vec2 r = rot2(0.42) * (uv * freq);
    vec2 cell = fract(r) - 0.5;
    float radius = clamp(fill, 0.02, 0.62);
    return smoothstep(radius + 0.06, radius - 0.04, length(cell));
}

// Evaluate appearing & disappearing shader selector across 3D position p.
void evalShaderRegion(vec3 pLocal, out float altWeight, out int altStyle, out float portalRim) {
    altWeight = 0.0;
    altStyle = 0;
    portalRim = 0.0;

    // 1. Automatic periodic Spider-Verse multiverse sweep (2.8s..5.0s cycle).
    float sweep = uStyle.x;
    if (sweep > 0.001) {
        // Appears cleanly from top-right to bottom-left, holds briefly, then retracts.
        float waveCoord = (pLocal.y * 0.72 + pLocal.x * 0.45) + 0.08 * sin(pLocal.y * 16.0 + uTime.y * 12.0);
        float front = mix(1.35, -1.35, smoothstep(0.0, 0.45, sweep));
        float back  = mix(1.45, -1.45, smoothstep(0.50, 1.00, sweep));
        float m = smoothstep(front - 0.10, front + 0.04, waveCoord)
                * (1.0 - smoothstep(back - 0.10, back + 0.04, waveCoord));
        float r1 = exp(-pow((waveCoord - front) / 0.055, 2.0)) * smoothstep(0.0, 0.1, sweep) * (1.0 - smoothstep(0.45, 0.58, sweep));
        float r2 = exp(-pow((waveCoord - back)  / 0.055, 2.0)) * smoothstep(0.48, 0.58, sweep) * (1.0 - smoothstep(0.92, 1.0, sweep));
        if (m > altWeight) {
            altWeight = m;
            altStyle = int(floor(uStyle.y + 0.5));
        }
        portalRim += (r1 + r2);
    }

    // 2. User click / G-key 3D expanding multiverse portal spheres.
    for (int i = 0; i < 4; ++i) {
        if (i >= uPulseCount) break;
        vec3 origLocal = toLocalVec(uPulseA[i].xyz);
        float ageN = uPulseA[i].w;
        float radius = ageN * 2.25;
        float dist = length(pLocal - origLocal) + 0.045 * sin(pLocal.y * 28.0 + uTime.y * 15.0);
        float ring = exp(-pow((dist - radius) / 0.11, 2.0)) * (1.0 - smoothstep(0.55, 1.0, ageN));
        float inside = (1.0 - smoothstep(radius - 0.06, radius + 0.06, dist))
                     * smoothstep(0.0, 0.08, ageN) * (1.0 - smoothstep(0.50, 0.96, ageN));
        if (inside > altWeight) {
            altWeight = inside;
            altStyle = int(floor(uPulseB[i].x + 0.5));
        }
        portalRim += ring * 0.58 * uPulseB[i].y;
    }

    // 3. Random brief 12 FPS glitch strips flashing style #3 (Acid Anomaly).
    float g = uTime.z;
    if (g > 0.25) {
        float row = floor(pLocal.y * 14.0 + uTime.w * 2.3);
        float r = hash11(row * 3.7 + uTime.w * 11.1);
        if (r > 0.80) {
            altWeight = 1.0;
            altStyle = 3;
            portalRim += 0.35;
        }
    }
    portalRim = clamp(portalRim, 0.0, 1.6);
}

// Shade solid 3D spider point across all 4 Spider-Verse shader styles.
vec3 shadeSpiderSurface(vec3 pLocal, vec3 nLocal, vec3 rdLocal) {
    vec3 V = normalize(-rdLocal);
    float ndv = clamp(dot(nLocal, V), 0.0, 1.0);
    float fresnel = pow(1.0 - ndv, 2.35);

    vec3 L1 = normalize(vec3(-0.72, 0.58, 0.42));
    vec3 L2 = normalize(vec3(0.76, 0.42, 0.38));
    float diff1 = max(dot(nLocal, L1), 0.0);
    float diff2 = max(dot(nLocal, L2), 0.0);
    float ridge = smoothstep(0.30, 0.85, abs(nLocal.x) * 0.7 + abs(nLocal.y) * 0.4) * smoothstep(0.15, 0.72, fresnel);

    vec3 neonCol = coverNeonPalette(pLocal);
    float audioBoost = 1.0 + 0.45 * uAudio.x + 0.25 * uAudio.z;

    // --- Style 0: Iconic Black-Ink + Neon Rim + Center Ben-Day Dot Spider ---
    vec3 col0 = vec3(0.012, 0.012, 0.020);
    // Sharp chromatic rim light hugging the beveled legs & torso.
    col0 += neonCol * (fresnel * 1.55 + ridge * 0.95) * audioBoost;
    col0 += vec3(1.0, 0.10, 0.60) * pow(diff1, 3.0) * fresnel * 0.65;
    col0 += vec3(0.04, 0.94, 1.00) * pow(diff2, 3.0) * fresnel * 0.65;

    // Iconic torso center Ben-Day halftone dots (from the cover artwork!).
    float torsoMask = exp(-dot(pLocal.xy * vec2(5.2, 3.3), pLocal.xy * vec2(5.2, 3.3)));
    if (torsoMask > 0.05) {
        float dotG = benDayMask(pLocal.xy, 34.0, 0.36 * torsoMask);
        vec3 dotCol = mix(vec3(0.28, 0.36, 1.0), vec3(1.0, 0.14, 0.68), smoothstep(-0.08, 0.08, pLocal.y));
        dotCol = mix(dotCol, vec3(0.15, 1.0, 0.42), smoothstep(-0.18, -0.06, pLocal.y) * 0.85);
        col0 += dotCol * dotG * torsoMask * 1.15;
    }

    // Subtle specular comic Ben-Day highlights on bevels.
    float specDots = benDayMask(pLocal.xy + nLocal.xy * 0.04, 48.0, 0.34 * (diff1 + diff2) * 0.65);
    col0 += neonCol * specDots * 0.42;

    float altWeight;
    int altStyle;
    float portalRim;
    evalShaderRegion(pLocal, altWeight, altStyle, portalRim);

    vec3 altCol = col0;
    if (altWeight > 0.01 || portalRim > 0.01) {
        if (altStyle == 1) {
            // --- Style 1: Earth-928 (2099) Holographic Laser Wireframe ---
            vec3 wire = abs(fract(pLocal * 13.0) - 0.5);
            float grid = smoothstep(0.055, 0.015, min(wire.x, min(wire.y, wire.z)));
            float scan = 0.55 + 0.45 * sin(pLocal.y * 85.0 - uTime.x * 16.0);
            vec3 holo = mix(vec3(0.02, 0.88, 1.0), vec3(1.0, 0.14, 0.36), smoothstep(0.25, 0.9, fresnel));
            altCol = vec3(0.03, 0.04, 0.14) + holo * (grid * 1.25 + fresnel * 1.45) * scan;
        } else if (altStyle == 2) {
            // --- Style 2: Spider-Punk CMYK Halftone & Cross-Hatching ---
            float cel = step(0.32, diff1 * 0.7 + diff2 * 0.5);
            float dots = benDayMask(pLocal.xy, 30.0, 0.35);
            float hatch = smoothstep(0.12, 0.02, abs(fract((pLocal.x + pLocal.y) * 26.0) - 0.5));
            vec3 inkCol = mix(vec3(0.06, 0.03, 0.12), vec3(1.0, 0.14, 0.64), cel);
            inkCol = mix(inkCol, vec3(1.0, 0.92, 0.10), dots * cel);
            inkCol += vec3(0.05, 0.92, 1.0) * hatch * (1.0 - cel) * 0.55;
            inkCol *= smoothstep(0.08, 0.22, ndv); // bold black inked outline
            altCol = inkCol + neonCol * fresnel * 0.45;
        } else {
            // --- Style 3: Acid Multiverse Anomaly / X-Ray Glitch ---
            float band = step(0.52, hash11(floor(pLocal.y * 28.0 + uTime.w * 3.1)));
            vec3 xCol = mix(vec3(0.22, 1.0, 0.28), vec3(1.0, 0.08, 0.72), band);
            altCol = xCol * (pow(fresnel, 1.2) * 1.9 + 0.25) + vec3(0.0, 0.95, 1.0) * pow(ridge, 1.5);
        }
    }

    vec3 outCol = mix(col0, altCol, altWeight);
    // Glowing multiverse portal boundary seam between appearing/disappearing shaders.
    vec3 rimGlow = mix(vec3(0.04, 0.95, 1.0), vec3(1.0, 0.12, 0.74), 0.5 + 0.5 * sin(pLocal.y * 20.0 + uTime.x * 9.0));
    outCol += rimGlow * portalRim * 0.65;
    return outCol;
}

// Iconic glowing Ben-Day halftone crescent webbing & spray-paint pockets on the z ~ -0.02 mid-plane.
vec3 evalCoverHalftonePlate(vec2 p2) {
    vec2 q = vec2(abs(p2.x), p2.y);

    // Upper crescent pocket between Leg 1 & Leg 2 + lower crescent pocket between Leg 3 & Leg 4.
    float arcUp = exp(-pow((q.x - (0.31 - 0.18 * (q.y - 0.45) * (q.y - 0.45))) / 0.145, 2.0))
                * smoothstep(-0.02, 0.18, q.y) * (1.0 - smoothstep(0.62, 0.86, q.y));
    float arcDn = exp(-pow((q.x - (0.33 - 0.16 * (q.y + 0.46) * (q.y + 0.46))) / 0.155, 2.0))
                * smoothstep(-0.84, -0.58, q.y) * (1.0 - smoothstep(-0.18, 0.04, q.y));
    float midBridge = exp(-dot((q - vec2(0.22, -0.06)) * vec2(4.2, 6.0), (q - vec2(0.22, -0.06)) * vec2(4.2, 6.0)));

    float field = max(max(arcUp, arcDn), midBridge * 0.90);
    if (field < 0.03) return vec3(0.0);

    // Spray-paint speckle mist & ragged outer edges.
    float speck = hash21(floor(p2 * 185.0 + vec2(0.0, floor(uTime.y * 12.0) * 0.0)));
    float mist = smoothstep(0.10, 0.55, field) * (0.45 + 0.55 * vnoise2(p2 * 11.0));
    float dots = benDayMask(p2, 34.0, 0.48 * field);

    // Left flank = scorching Hot Magenta / Neon Red; Right flank = Cyan / Acid Lime / Yellow / Magenta.
    float side = smoothstep(-0.05, 0.05, p2.x);
    vec3 colLeft = mix(vec3(1.00, 0.05, 0.56), vec3(1.00, 0.22, 0.08),
                       smoothstep(0.15, 0.75, vnoise2(p2 * 6.5 + vec2(1.2, 0.5))));
    colLeft = mix(colLeft, vec3(0.55, 0.15, 1.00), smoothstep(0.45, 0.85, p2.y));

    vec3 colRight = mix(vec3(0.02, 0.92, 1.00), vec3(0.24, 1.00, 0.18),
                        smoothstep(0.25, 0.78, vnoise2(p2 * 7.2 + vec2(-2.1, 1.7))));
    colRight = mix(colRight, vec3(1.00, 0.86, 0.05), smoothstep(0.48, 0.88, p2.y));
    colRight = mix(colRight, vec3(1.00, 0.08, 0.62), smoothstep(-0.38, -0.04, p2.y) * smoothstep(-0.02, -0.20, p2.y));

    vec3 baseCol = mix(colLeft, colRight, side);

    float audioPulse = 0.88 + 0.45 * uAudio.x + 0.25 * uAudio.z;
    float sprayDots = smoothstep(0.93, 0.995, speck) * smoothstep(0.05, 0.35, field);

    vec3 outCol = baseCol * (dots * 1.15 * field + mist * 0.42 + sprayDots * 1.1) * audioPulse;

    // When an appearing shader sweeps over the halftone plate, tint/invert it with that universe's style!
    float altW; int altS; float rim;
    evalShaderRegion(vec3(p2, 0.0), altW, altS, rim);
    if (altW > 0.02) {
        vec3 altTone = (altS == 1) ? vec3(0.04, 0.92, 1.0)
                     : (altS == 2) ? vec3(1.0, 0.90, 0.08)
                                   : vec3(0.25, 1.0, 0.22);
        outCol = mix(outCol, altTone * (dots * 1.3 + mist * 0.35), altW * 0.85);
    }
    outCol += vec3(0.08, 0.94, 1.0) * rim * field * 0.7;
    return outCol;
}

// Spider-Sense comic zig-zag tingle arcs flashing around the spider crown on glitches & clicks.
vec3 evalSpiderSense(vec2 p2) {
    float s = max(uStyle.w, uTime.z * 0.85);
    if (s <= 0.03) return vec3(0.0);

    vec2 q = vec2(abs(p2.x), p2.y);
    vec3 acc = vec3(0.0);
    for (int k = 0; k < 3; ++k) {
        float fk = float(k);
        vec2 c = vec2(0.14 + fk * 0.14, 0.48 - fk * 0.11);
        vec2 rel = q - c;
        float zig = 0.032 * sin(rel.y * 55.0 + uTime.w * 4.0 + fk * 2.1);
        float d = abs(rel.x - zig) + max(0.0, abs(rel.y) - 0.18) * 1.5;
        float line = smoothstep(0.018, 0.004, d);
        vec3 arcCol = (k == 1) ? vec3(0.04, 0.95, 1.0) : vec3(1.0, 0.10, 0.66);
        acc += arcCol * line;
    }
    return acc * s * 1.25;
}

// Background 3D multiverse glitch shards & portal rings (hidden at front-on rest, alive on orbit/glitches).
vec3 evalMultiverseWorld(vec3 ro, vec3 rd) {
    float reveal = clamp(uStyle.z * 0.85 + uTime.z * 0.95 + uAudio.x * 0.45, 0.0, 1.0);
    if (reveal <= 0.02) return vec3(0.0);

    vec3 bg = vec3(0.0);
    // Intersect deep back portal ring plane at world z = -1.65.
    if (abs(rd.z) > 0.05) {
        float t = (-1.65 - ro.z) / rd.z;
        if (t > 0.0) {
            vec2 wp = ro.xy + t * rd.xy;
            float r = length(wp);
            float ang = atan(wp.y, wp.x);
            float rings = smoothstep(0.035, 0.006, abs(fract(r * 1.45 - uTime.x * 0.12) - 0.5) - 0.46);
            float spokes = smoothstep(0.022, 0.004, abs(fract(ang / 0.523599 + 0.5) - 0.5) - 0.48);
            float fade = exp(-r * 0.55) * smoothstep(0.45, 1.3, r);
            vec3 webCol = mix(vec3(1.0, 0.08, 0.62), vec3(0.04, 0.92, 1.0), 0.5 + 0.5 * sin(ang * 3.0 + r * 2.0));
            bg += webCol * (rings * 0.65 + spokes * 0.25) * fade * reveal * 0.35;
        }
    }

    // 12 FPS popping comic glitch rectangles floating in depth spheres.
    vec2 cell = floor(vec2(rd.x, rd.y) * vec2(12.0, 22.0) + vec2(0.0, uTime.w * 0.35));
    float rnd = hash21(cell + vec2(uTime.w * 3.1, 7.7));
    if (rnd > 0.968) {
        vec2 loc = fract(vec2(rd.x, rd.y) * vec2(12.0, 22.0) + vec2(0.0, uTime.w * 0.35));
        float rect = smoothstep(0.04, 0.08, loc.x) * (1.0 - smoothstep(0.92, 0.96, loc.x))
                   * smoothstep(0.18, 0.25, loc.y) * (1.0 - smoothstep(0.75, 0.82, loc.y));
        vec3 shardCol = (rnd > 0.988) ? vec3(1.0, 0.88, 0.10)
                      : (rnd > 0.978) ? vec3(0.02, 0.94, 1.0)
                                      : vec3(1.0, 0.06, 0.64);
        bg += shardCol * rect * reveal * 0.55;
    }

    return bg;
}

vec2 boxIntersect(vec3 ro, vec3 rd, vec3 boxHalf) {
    vec3 inv = 1.0 / mix(rd, vec3(1e-5), lessThan(abs(rd), vec3(1e-5)));
    vec3 t0 = (-boxHalf - ro) * inv;
    vec3 t1 = ( boxHalf - ro) * inv;
    vec3 tMin = min(t0, t1);
    vec3 tMax = max(t0, t1);
    return vec2(max(max(tMin.x, tMin.y), tMin.z),
                min(min(tMax.x, tMax.y), tMax.z));
}

void main() {
    vec2 ndc = vec2(vUv.x - 0.5, 0.5 - vUv.y) * 2.0;
    ndc.x *= uRes.x / max(uRes.y, 1.0);

    vec3 rd = normalize(uCamFwd + uCamRight * (ndc.x * uTanHalfFov) + uCamUp * (ndc.y * uTanHalfFov));
    vec3 ro = uCamPos;

    // 1. Deep 3D multiverse background.
    vec3 col = evalMultiverseWorld(ro, rd);

    // 2. Transform ray into spider's local 3D coordinate space.
    vec3 lro = toLocalVec(ro);
    vec3 lrd = normalize(toLocal(rd));

    // Raymarch solid 3D spider emblem inside bounding box.
    float tHit = 1e9;
    vec3 hitPosLocal = vec3(0.0);
    vec2 bb = boxIntersect(lro, lrd, vec3(0.74, 1.02, 0.26));
    if (bb.y > max(bb.x, 0.0)) {
        float t = max(bb.x, 0.0);
        for (int i = 0; i < 52; ++i) {
            vec3 p = lro + lrd * t;
            float d = sdSpider3D(p);
            if (d < 0.0018) {
                tHit = t;
                hitPosLocal = p;
                break;
            }
            t += max(d * 0.85, 0.0025);
            if (t > bb.y) break;
        }
    }

    // 3. Depth-sorted 3D parallax planes in spider local space:
    //    (a) Back CMYK echo plate at z = -0.14
    //    (b) Iconic Ben-Day halftone & spray plate at z = -0.02
    //    (c) Front CMYK glitch echo + Spider-Sense + click portal ring at z = +0.12
    float splitAmt = 0.022 + 0.095 * uTime.z + 0.025 * uAudio.x;

    vec3 backLayer = vec3(0.0);
    vec3 midHalftone = vec3(0.0);
    vec3 frontGhost = vec3(0.0);

    if (abs(lrd.z) > 0.05) {
        // Back cyan/violet CMYK echo at z = -0.14 (appears on glitches, motion & 3D orbit).
        float echoVis = clamp(uTime.z * 0.95 + uStyle.z * 0.55 + uAudio.x * 0.20, 0.0, 1.0);
        float tBack = (-0.14 - lro.z) / lrd.z;
        if (tBack > 0.0 && tBack < tHit && echoVis > 0.02) {
            vec2 pB = lro.xy + tBack * lrd.xy;
            float eB = spiderEcho2D(pB + vec2(splitAmt, -splitAmt * 0.4));
            float rimB = smoothstep(0.018, 0.002, abs(eB));
            backLayer += vec3(0.02, 0.88, 1.00) * rimB * echoVis * 0.75;
        }

        // Mid neon halftone webbing plate at z = -0.02 (tucked right between & behind front legs!).
        float tMid = (-0.02 - lro.z) / lrd.z;
        if (tMid > 0.0 && tMid < tHit) {
            vec2 pM = lro.xy + tMid * lrd.xy;
            midHalftone += evalCoverHalftonePlate(pM);
        }

        // Front magenta/lime CMYK glitch echo + Spider-Sense arcs at z = +0.12.
        float tFront = (0.12 - lro.z) / lrd.z;
        if (tFront > 0.0 && tFront < tHit) {
            vec2 pF = lro.xy + tFront * lrd.xy;
            if (echoVis > 0.02) {
                float eF = spiderEcho2D(pF - vec2(splitAmt, splitAmt * 0.35));
                float rimF = smoothstep(0.016, 0.002, abs(eF));
                frontGhost += vec3(1.00, 0.06, 0.62) * rimF * echoVis * 0.72;
            }
            frontGhost += evalSpiderSense(pF);

            // Expanding neon portal rings on mouse click.
            for (int i = 0; i < 4; ++i) {
                if (i >= uPulseCount) break;
                vec3 oLoc = toLocalVec(uPulseA[i].xyz);
                float ageN = uPulseA[i].w;
                float r = ageN * 2.25;
                float ringD = abs(length(pF - oLoc.xy) - r);
                float ringMask = smoothstep(0.032, 0.003, ringD) * (1.0 - smoothstep(0.45, 1.0, ageN));
                vec3 pCol = (int(uPulseB[i].x + 0.5) == 1) ? vec3(0.04, 0.95, 1.0)
                          : (int(uPulseB[i].x + 0.5) == 2) ? vec3(1.0, 0.14, 0.66)
                                                           : vec3(0.28, 1.0, 0.22);
                frontGhost += pCol * ringMask * uPulseB[i].y * 0.55;
            }
        }
    }

    // Composite solid 3D spider on top of behind-plates, then front ghost echoes on top.
    col += backLayer + midHalftone;
    if (tHit < 1e8) {
        vec3 nLocal = calcNormal(hitPosLocal);
        col = shadeSpiderSurface(hitPosLocal, nLocal, lrd);
    }
    col += frontGhost;

    // 4. Subtle Spider-Verse chromatic edge vignette + glitch horizontal scan pulse (keeps blacks pure!).
    float rad = length(ndc);
    float edgeSplit = (0.008 * uTime.z + 0.002 * uStyle.z) * smoothstep(0.35, 1.4, rad);
    col.r += edgeSplit * 0.35 * (col.g + col.b);

    // Subtle analog print grain (masked to non-pure-black regions so black stays rich #000).
    float luma = dot(col, vec3(0.299, 0.587, 0.114));
    float grain = (hash21(gl_FragCoord.xy + vec2(floor(uTime.y * 12.0) * 17.0, 11.0)) - 0.5) * 0.032;
    col += vec3(grain) * smoothstep(0.02, 0.25, luma);

    // Filmic tone-curve preserving bright saturated neons.
    col = col / (1.0 + col * 0.22);
    fragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
