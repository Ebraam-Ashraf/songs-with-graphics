#version 330 core

in vec2 vUv;
out vec4 fragColor;

uniform vec2  uRes;
uniform vec3  uCamPos;
uniform vec3  uCamForward;
uniform vec3  uCamRight;
uniform vec3  uCamUp;
uniform float uTanHalfFov;

uniform vec4  uPrismPose;   // x, y, angle, R
uniform float uPrismHalfZ;
uniform vec2  uWhiteStart;
uniform vec2  uWhiteEnd;
uniform int   uHitPrism;
uniform vec2  uReflStart;
uniform vec2  uReflDir;
uniform float uReflStrength;

uniform vec2  uEntry;
uniform vec2  uExit1[7];
uniform vec2  uExit2[7];
uniform vec2  uOutPos[7];
uniform vec2  uOutDir[7];
uniform vec3  uRayFlags[7]; // x = exited, y = hasTir, z = exitFace1

uniform vec4  uAudio;       // bass, mid, treble, time
uniform float uTilt;        // 0 front-on .. 1 tilted 3D

const float kSqrt3Half = 0.86602540378;
const float kFloorY = -0.34;

float hash01(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

vec2 rot2(vec2 p, float a) {
    float c = cos(a);
    float s = sin(a);
    return vec2(p.x * c - p.y * s, p.x * s + p.y * c);
}

float distToSegment2D(vec2 p, vec2 a, vec2 b, out float segT) {
    vec2 ab = b - a;
    float len2 = max(dot(ab, ab), 1e-8);
    segT = clamp(dot(p - a, ab) / len2, 0.0, 1.0);
    return length(p - (a + segT * ab));
}

float distToRay2D(vec2 p, vec2 o, vec2 d, out float rayT) {
    rayT = max(0.0, dot(p - o, d));
    return length(p - (o + rayT * d));
}

// Closest distance from 3D camera ray (O, D) to a 3D line segment A..B (at z = 0).
float rayToSeg3D(vec3 O, vec3 D, vec2 a2, vec2 b2, out float tRay, out float segT) {
    vec3 A = vec3(a2, 0.0);
    vec2 ab2 = b2 - a2;
    float lenE = max(length(ab2), 1e-6);
    vec3 uE = vec3(ab2 / lenE, 0.0);
    vec3 w0 = O - A;

    float b = dot(D, uE);
    float d = dot(D, w0);
    float e = dot(uE, w0);
    float denom = 1.0 - b * b;

    float sC = 0.0;
    if (denom > 1e-5) {
        sC = (e - b * d) / denom;
    } else {
        tRay = max(0.0, -d);
        sC = dot(O + tRay * D - A, uE);
    }
    sC = clamp(sC, 0.0, lenE);
    segT = sC / lenE;
    tRay = max(0.0, dot(A + sC * uE - O, D));
    vec3 pRay = O + tRay * D;
    vec3 pSeg = A + sC * uE;
    return length(pRay - pSeg);
}

// Closest distance from 3D camera ray (O, D) to a 2D infinite ray at z = 0.
float rayToInfRay3D(vec3 O, vec3 D, vec2 o2, vec2 d2, out float tRay, out float sRay) {
    vec3 A = vec3(o2, 0.0);
    vec3 uE = vec3(normalize(d2), 0.0);
    vec3 w0 = O - A;

    float b = dot(D, uE);
    float d = dot(D, w0);
    float e = dot(uE, w0);
    float denom = 1.0 - b * b;

    float sC = 0.0;
    if (denom > 1e-5) {
        sC = (e - b * d) / denom;
    } else {
        tRay = max(0.0, -d);
        sC = dot(O + tRay * D - A, uE);
    }
    sC = max(0.0, sC);
    sRay = sC;
    tRay = max(0.0, dot(A + sC * uE - O, D));
    vec3 pRay = O + tRay * D;
    vec3 pSeg = A + sC * uE;
    return length(pRay - pSeg);
}

vec3 bandColor(int k) {
    if (k == 0) return vec3(0.95, 0.14, 0.14); // Red
    if (k == 1) return vec3(0.97, 0.53, 0.11); // Orange
    if (k == 2) return vec3(0.98, 0.90, 0.16); // Yellow
    if (k == 3) return vec3(0.19, 0.74, 0.34); // Green
    if (k == 4) return vec3(0.13, 0.62, 0.85); // Cyan-Blue
    return vec3(0.49, 0.29, 0.68);             // Violet
}

// Evaluates the 6 dispersion bands at 2D point p in the optical plane.
vec3 evalRainbow2D(vec2 p, float aaWidth, out float outMask) {
    vec3 col = vec3(0.0);
    float maxMask = 0.0;

    for (int k = 0; k < 6; ++k) {
        if (uRayFlags[k].x < 0.5) continue;

        vec2 p0 = uOutPos[k];
        vec2 d0 = uOutDir[k];
        bool sameFace = (uRayFlags[k + 1].x > 0.5) &&
                        (abs(uRayFlags[k].z - uRayFlags[k + 1].z) < 0.2) &&
                        (abs(uRayFlags[k].y - uRayFlags[k + 1].y) < 0.2);

        float bandVal = 0.0;
        float glowVal = 0.0;
        float distFade = 1.0;

        if (sameFace) {
            vec2 p1 = uOutPos[k + 1];
            vec2 d1 = uOutDir[k + 1];
            vec2 midP = 0.5 * (p0 + p1) + 0.5 * (d0 + d1);

            vec2 n0 = vec2(-d0.y, d0.x);
            if (dot(midP - p0, n0) < 0.0) n0 = -n0;
            vec2 n1 = vec2(-d1.y, d1.x);
            if (dot(midP - p1, n1) < 0.0) n1 = -n1;

            vec2 edgeVec = p1 - p0;
            float edgeLen = length(edgeVec);
            vec2 ne = (edgeLen > 1e-5) ? vec2(-edgeVec.y, edgeVec.x) / edgeLen : normalize(d0 + d1);
            if (dot(d0 + d1, ne) < 0.0) ne = -ne;

            float sd = min(min(dot(p - p0, n0), dot(p - p1, n1)), dot(p - p0, ne));
            float rayDist = max(0.0, dot(p - 0.5 * (p0 + p1), normalize(d0 + d1)));
            float edgeAA = max(aaWidth, 0.0022 + 0.0012 * rayDist);

            bandVal = smoothstep(-edgeAA, edgeAA, sd);
            glowVal = exp(-max(0.0, -sd) * 28.0) * smoothstep(-0.04, 0.02, dot(p - p0, ne)) * 0.22;
            distFade = 1.0 - smoothstep(2.4, 5.8, rayDist);
        } else {
            // Split/TIR beam: render cleanly as an individual spectral beam.
            float sT = 0.0;
            float dRay = distToRay2D(p, p0, d0, sT);
            float halfW = 0.012 + 0.004 * sT;
            bandVal = 1.0 - smoothstep(halfW - aaWidth, halfW + aaWidth, dRay);
            glowVal = exp(-dRay * 32.0) * 0.25;
            distFade = 1.0 - smoothstep(2.4, 5.2, sT);
        }

        float energy = (bandVal + glowVal) * distFade;
        col += bandColor(k) * energy;
        maxMask = max(maxMask, bandVal * distFade);
    }

    outMask = clamp(maxMask, 0.0, 1.0);
    return col;
}

// Evaluates external beams (white + reflection + rainbow) with 3D sheet thickness
// and splits intensity into front-of-prism (t < tEnter) and behind-prism (t > tExit).
void evalExternalBeams(vec3 O, vec3 D, float tEnter, float tExit, bool hitPrism3D,
                       float pixelSize, float audioBoost,
                       out vec3 frontCol, out vec3 backCol) {
    frontCol = vec3(0.0);
    backCol = vec3(0.0);

    // 1. Incoming constant white beam (3D cylindrical laser).
    {
        float tW = 0.0, sW = 0.0;
        float dW = rayToSeg3D(O, D, uWhiteStart, uWhiteEnd, tW, sW);
        float rCore = max(0.0085, 0.85 * pixelSize);
        float core = 1.0 - smoothstep(rCore - pixelSize, rCore + pixelSize, dW);
        float halo = exp(-dW * 38.0) * (0.28 + 0.14 * audioBoost);
        vec3 wCol = vec3(1.0) * (core + halo);

        bool occluded = hitPrism3D && (tW > tEnter) && (tW < tExit);
        if (!occluded) {
            if (!hitPrism3D || tW <= tEnter) frontCol += wCol;
            else backCol += wCol;
        }
    }

    // 2. Outer glass Fresnel reflection ray.
    if (uHitPrism == 1 && uReflStrength > 0.01) {
        float tR = 0.0, sR = 0.0;
        float dR = rayToInfRay3D(O, D, uReflStart, uReflDir, tR, sR);
        float rCore = max(0.006, 0.7 * pixelSize);
        float core = 1.0 - smoothstep(rCore - pixelSize, rCore + pixelSize, dR);
        float fade = (1.0 - smoothstep(0.4, 2.2, sR)) * uReflStrength;
        vec3 rCol = vec3(0.86, 0.92, 0.98) * (core * 0.75 + exp(-dR * 45.0) * 0.25) * fade;
        if (!hitPrism3D || tR <= tEnter) frontCol += rCol;
        else backCol += rCol;
    }

    // 3. 6 Rainbow spectral bands (3D sheet across z in [-sheetHz, +sheetHz]).
    if (uHitPrism == 1) {
        float sheetHz = mix(0.015, 0.048, uTilt);
        float dzSafe = (abs(D.z) > 1e-4) ? D.z : (D.z >= 0.0 ? 1e-4 : -1e-4);
        float tA = (-sheetHz - O.z) / dzSafe;
        float tB = ( sheetHz - O.z) / dzSafe;
        float tLo = max(0.0, min(tA, tB));
        float tHi = min(9.0, max(tA, tB));

        if (tHi > tLo) {
            const int kSamples = 4;
            float invS = 1.0 / float(kSamples);
            for (int s = 0; s < kSamples; ++s) {
                float u = (float(s) + 0.5) * invS;
                float ts = mix(tLo, tHi, u);
                vec3 P = O + ts * D;
                float zWeight = smoothstep(sheetHz, 0.0, abs(P.z));
                float rMask = 0.0;
                float aaW = max(0.0020, pixelSize * ts * 0.55);
                vec3 rCol = evalRainbow2D(P.xy, aaW, rMask) * (invS * (1.0 + 0.22 * audioBoost)) * (0.55 + 0.45 * zWeight);

                bool inside = hitPrism3D && (ts > tEnter + 0.002) && (ts < tExit - 0.002);
                if (!inside) {
                    if (!hitPrism3D || ts <= tEnter + 0.002) frontCol += rCol;
                    else backCol += rCol;
                }
            }
        }
    }
}

// 5-plane convex polyhedron ray intersection for the 3D equilateral crystal prism.
bool intersectPrism3D(vec3 O, vec3 D, out float tEnter, out float tExit,
                      out vec3 nEnter, out vec3 nExit, out float edgeProxy) {
    vec2 locOxy = rot2(O.xy - uPrismPose.xy, -uPrismPose.z);
    vec2 locDxy = rot2(D.xy, -uPrismPose.z);
    vec3 locO = vec3(locOxy, O.z);
    vec3 locD = vec3(locDxy, D.z);

    float halfR = 0.5 * uPrismPose.w;
    vec3 planesN[5];
    float planesD[5];
    planesN[0] = vec3(-kSqrt3Half, 0.5, 0.0);  planesD[0] = halfR;
    planesN[1] = vec3(0.0, -1.0, 0.0);         planesD[1] = halfR;
    planesN[2] = vec3(kSqrt3Half, 0.5, 0.0);   planesD[2] = halfR;
    planesN[3] = vec3(0.0, 0.0, 1.0);          planesD[3] = uPrismHalfZ;
    planesN[4] = vec3(0.0, 0.0, -1.0);         planesD[4] = uPrismHalfZ;

    float tMin = -1e9;
    float tMax = 1e9;
    int hitIn = -1;
    int hitOut = -1;

    for (int i = 0; i < 5; ++i) {
        float denom = dot(planesN[i], locD);
        float num = planesD[i] - dot(planesN[i], locO);
        if (abs(denom) < 1e-6) {
            if (num < 0.0) return false;
        } else {
            float t = num / denom;
            if (denom < 0.0) {
                if (t > tMin) {
                    tMin = t;
                    hitIn = i;
                }
            } else {
                if (t < tMax) {
                    tMax = t;
                    hitOut = i;
                }
            }
            if (tMin > tMax) return false;
        }
    }

    if (tMax <= 0.0) return false;
    tEnter = max(0.0, tMin);
    tExit = tMax;

    vec3 locNin = (hitIn >= 0) ? planesN[hitIn] : vec3(0.0, 0.0, 1.0);
    vec3 locNout = (hitOut >= 0) ? planesN[hitOut] : vec3(0.0, 0.0, -1.0);
    nEnter = vec3(rot2(locNin.xy, uPrismPose.z), locNin.z);
    nExit = vec3(rot2(locNout.xy, uPrismPose.z), locNout.z);

    // Distance to nearest prism bevel edge at entry & exit surface for frosty crystal edges.
    vec3 pIn = locO + tEnter * locD;
    vec3 pOut = locO + tExit * locD;
    float dEdgeIn = 1e9;
    float dEdgeOut = 1e9;
    for (int i = 0; i < 5; ++i) {
        if (i != hitIn)  dEdgeIn  = min(dEdgeIn,  abs(planesD[i] - dot(planesN[i], pIn)));
        if (i != hitOut) dEdgeOut = min(dEdgeOut, abs(planesD[i] - dot(planesN[i], pOut)));
    }
    edgeProxy = min(dEdgeIn, dEdgeOut * mix(2.2, 1.15, uTilt));
    return true;
}

// Evaluates the iconic smoky white internal dispersion cone inside the prism.
vec3 evalInternalPrismLight(vec2 p, float audioBoost) {
    if (uHitPrism == 0) return vec3(0.0);

    vec2 pTop = uExit1[0];
    vec2 pBot = uExit1[6];
    vec2 dTop = pTop - uEntry;
    vec2 dBot = pBot - uEntry;
    float lenTop = length(dTop);
    float lenBot = length(dBot);
    if (lenTop < 1e-4 || lenBot < 1e-4) return vec3(0.0);

    vec2 uTop = dTop / lenTop;
    vec2 uBot = dBot / lenBot;
    vec2 midP = 0.5 * (pTop + pBot);

    vec2 nTop = vec2(-uTop.y, uTop.x);
    if (dot(midP - uEntry, nTop) < 0.0) nTop = -nTop;
    vec2 nBot = vec2(-uBot.y, uBot.x);
    if (dot(midP - uEntry, nBot) < 0.0) nBot = -nBot;

    float sd = min(dot(p - uEntry, nTop), dot(p - uEntry, nBot));
    float distEntry = length(p - uEntry);
    float maxSpan = max(lenTop, lenBot);
    float along = clamp(distEntry / max(maxSpan, 1e-4), 0.0, 1.0);

    // Smoky fading fan from entry point toward right face (matches Dark Side of the Moon cover).
    float inside = smoothstep(-0.008, 0.008, sd) * smoothstep(0.0, 0.015, dot(p - uEntry, normalize(uTop + uBot)));
    float fadeOut = (1.0 - smoothstep(0.15, 0.92, along));
    float grain = 0.82 + 0.36 * hash01(floor(p * 320.0));
    vec3 col = vec3(0.84, 0.89, 0.93) * inside * fadeOut * fadeOut * grain * (0.62 + 0.18 * audioBoost);

        // Subtle colored TIR bounce beams inside the glass when Total Internal Reflection occurs.
        for (int k = 0; k < 6; ++k) {
            if (uRayFlags[k].y > 0.5) {
                float s1 = 0.0;
                float dTir = distToSegment2D(p, uExit1[k], uExit2[k], s1);
                float beam = exp(-dTir * 55.0) * 0.55;
                col += bandColor(k) * beam;
            }
        }
    return col;
}

void main() {
    vec2 ndc = vec2((vUv.x - 0.5) * 2.0 * uRes.x / uRes.y, (0.5 - vUv.y) * 2.0);
    vec2 uv = ndc * uTanHalfFov;
    vec3 D = normalize(uCamForward + uCamRight * uv.x + uCamUp * uv.y);

    float pixelSize = (2.0 / max(1.0, uRes.y)) * uTanHalfFov;
    float audioBoost = clamp(uAudio.x * 0.6 + uAudio.y * 0.4, 0.0, 1.0);

    // 1. Intersect 3D crystal prism.
    float tEnter = 1e9, tExit = 1e9, edgeProxy = 1.0;
    vec3 nEnter = vec3(0.0), nExit = vec3(0.0);
    bool hitPrism3D = intersectPrism3D(uCamPos, D, tEnter, tExit, nEnter, nExit, edgeProxy);

    // 2. Evaluate background, optional 3D obsidian floor (only when tilted), and external beams.
    vec3 bg = vec3(0.0);

    if (uTilt > 0.01 && D.y < -0.01) {
        float tFloor = (kFloorY - uCamPos.y) / D.y;
        if (tFloor > 0.0 && tFloor < 14.0) {
            vec3 pFl = uCamPos + tFloor * D;
            float rFlMask = 0.0;
            vec3 rFl = evalRainbow2D(vec2(pFl.x, kFloorY + 0.10), 0.06, rFlMask) * exp(-abs(pFl.z) * 2.8);
            float wFl = 0.0;
            {
                float sW = 0.0;
                float dW = distToSegment2D(vec2(pFl.x, kFloorY + 0.15), uWhiteStart, uWhiteEnd, sW);
                wFl = exp(-dW * 4.0) * exp(-abs(pFl.z) * 3.5) * 0.16;
            }
            // Soft shadow under the prism on the optical floor.
            float dPrismFl = length(pFl.xz - vec2(uPrismPose.x, 0.0));
            float sh = 1.0 - 0.72 * (1.0 - smoothstep(0.28, 0.68, dPrismFl));
            float distFog = 1.0 - smoothstep(2.2, 7.5, tFloor);
            vec3 floorCol = (vec3(0.018, 0.020, 0.026) + rFl * 0.35 + vec3(wFl)) * sh * distFog;
            bg = mix(bg, floorCol, uTilt);
        }
    }

    vec3 frontBeams = vec3(0.0);
    vec3 backBeams = vec3(0.0);
    evalExternalBeams(uCamPos, D, tEnter, tExit, hitPrism3D, pixelSize, audioBoost, frontBeams, backBeams);

    bg += backBeams;

    // 3. Composite translucent 3D crystal prism with smoky dispersion & beveled edges.
    if (hitPrism3D) {
        vec3 pIn = uCamPos + tEnter * D;
        vec3 pMid = uCamPos + 0.5 * (tEnter + tExit) * D;
        float thickness = tExit - tEnter;

        // Smoked dark crystal base + subtle glass tint.
        vec3 glassBase = vec3(0.012, 0.016, 0.022) + vec3(0.015, 0.022, 0.030) * clamp(thickness * 1.4, 0.0, 1.0);
        // Back beams attenuate slightly through smoked crystal.
        vec3 prismCol = mix(bg * 0.25 + glassBase, glassBase, 0.65);

        // Iconic smoky dispersion wedge inside the prism.
        prismCol += evalInternalPrismLight(pMid.xy, audioBoost);

        // Frosty cyan-white crystal bevel edge glow (matches cover + highlights all 3D edges).
        float edgeThick = 0.018 + 0.014 * uTilt;
        float edgeGlow = exp(-edgeProxy / edgeThick) * 0.68 + smoothstep(0.011, 0.0, edgeProxy) * 0.36;
        prismCol += vec3(0.68, 0.80, 0.86) * edgeGlow;

        // 3D Fresnel glass reflection & specular highlights on tilted crystal faces.
        float ndv = max(0.0, -dot(D, nEnter));
        float fresnel = pow(1.0 - ndv, 4.0);
        vec3 L1 = normalize(vec3(-0.45, 0.72, 0.52));
        vec3 H1 = normalize(L1 - D);
        float spec = pow(max(0.0, dot(nEnter, H1)), 64.0) * 0.55;
        prismCol += vec3(0.75, 0.86, 0.94) * (fresnel * (0.28 + 0.45 * uTilt) + spec * (0.15 + 0.85 * uTilt));

        // Subtle back-face specular when orbited in 3D.
        float ndvOut = max(0.0, dot(D, nExit));
        float fresnelOut = pow(1.0 - ndvOut, 4.0);
        prismCol += vec3(0.55, 0.68, 0.78) * fresnelOut * 0.20 * uTilt;

        bg = prismCol;
    }

    bg += frontBeams;

    // 4. Subtle floating circular dust motes illuminated only inside the light beams.
    float beamEnergy = dot(frontBeams + backBeams, vec3(0.333));
    if (beamEnergy > 0.04) {
        vec2 dustUv = vUv * uRes * 0.14 + vec2(uAudio.w * 2.5, -uAudio.w * 1.1);
        vec2 dustCell = floor(dustUv);
        vec2 dustLocal = fract(dustUv) - 0.5;
        float rnd = hash01(dustCell);
        if (rnd > 0.991) {
            float glint = smoothstep(0.38, 0.05, length(dustLocal)) * ((rnd - 0.991) / 0.009);
            bg += (frontBeams + backBeams) * glint * (0.28 + 0.45 * uAudio.z);
        }
    }

    // Soft tone curve so overlapping glows stay rich without harsh clipping.
    vec3 outCol = bg / (vec3(1.0) + bg * 0.16);
    fragColor = vec4(clamp(outCol, 0.0, 1.0), 1.0);
}
