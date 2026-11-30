// ivcore.h - pure helpers for the IV camera plugin (no Android / game dependency, unit-testable)
#pragma once
#include <math.h>
#include <stdint.h>

namespace iv {

static inline bool Fin(float v) { return __builtin_isfinite(v); }

// CCam keeps  Front (3 floats)  directly followed by  Source (3 floats).
// At the start of a camera update Front still points from Source to the target.
// We do not know the exact CCam layout of this build, so we FIND that pair.
static inline bool TestFront(const uint8_t* cam, int off, const float* tgt) {
    const float* f = (const float*)(cam + off);
    const float* s = f + 3;
    for (int i = 0; i < 6; i++) if (!Fin(f[i])) return false;
    float fl = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (fabsf(fl - 1.0f) > 0.03f) return false;
    float dx = tgt[0] - s[0], dy = tgt[1] - s[1], dz = tgt[2] - s[2];
    float dl = sqrtf(dx * dx + dy * dy + dz * dz);
    if (dl < 1.0f || dl > 40.0f) return false;
    float cs = (f[0] * dx + f[1] * dy + f[2] * dz) / dl;
    return cs > 0.9f;
}

static inline int FindFront(const uint8_t* cam, const float* tgt, int hint) {
    if (hint >= 0 && TestFront(cam, hint, tgt)) return hint;
    for (int off = 0; off <= 0x300; off += 4) if (TestFront(cam, off, tgt)) return off;
    return -1;
}

// camera-left direction on the ground plane, from the camera's forward vector
static inline bool LeftOf(const float* front, float* lx, float* ly) {
    float l = sqrtf(front[0] * front[0] + front[1] * front[1]);
    if (l < 0.2f) return false;                 // looking straight up/down
    *lx = -front[1] / l; *ly = front[0] / l;
    return true;
}

// move `cur` toward `want` by at most `step`
static inline float Approach(float cur, float want, float step) {
    if (cur < want) { cur += step; if (cur > want) cur = want; }
    else if (cur > want) { cur -= step; if (cur < want) cur = want; }
    return cur;
}

} // namespace iv
