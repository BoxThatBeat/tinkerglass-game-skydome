// SPDX-License-Identifier: AGPL-3.0-or-later
#include "dome.h"

#include <math.h>

#define RAD (3.14159265358979f / 180.f)

typedef struct { float x, y, z; } v3;       /* x: ahead at yaw 0, y: right, z: up */

static v3 unit(float az, float el) {
    const float ce = cosf(el * RAD);
    return (v3){ ce * cosf(az * RAD), ce * sinf(az * RAD), sinf(el * RAD) };
}
static float dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

dome_cam dome_camera(int w, int h, float hfov_deg) {
    return (dome_cam){ w, h, (float)w / 2.f / tanf(hfov_deg / 2.f * RAD) };
}

float dome_radius_px(const dome_cam *c, float deg) { return c->focal * tanf(deg * RAD); }

float dome_angle(dome_dir a, dome_dir b) {
    float d = dot(unit(a.az, a.el), unit(b.az, b.el));
    if (d > 1.f) d = 1.f;
    if (d < -1.f) d = -1.f;
    return acosf(d) / RAD;
}

void dome_project(const dome_cam *c, const dome_att *a, dome_dir d, dome_proj *out) {
    const float sy = sinf(a->yaw * RAD), cy = cosf(a->yaw * RAD);
    const float sp = sinf(a->pitch * RAD), cp = cosf(a->pitch * RAD);
    const float sr = sinf(a->roll * RAD), cr = cosf(a->roll * RAD);
    const v3 fwd = { cp * cy, cp * sy, sp };
    const v3 right0 = { -sy, cy, 0 }, up0 = { -sp * cy, -sp * sy, cp };
    /* right side down: the camera's right axis turns towards the ground */
    const v3 right = { cr * right0.x - sr * up0.x, cr * right0.y - sr * up0.y, cr * right0.z - sr * up0.z };
    const v3 up = { sr * right0.x + cr * up0.x, sr * right0.y + cr * up0.y, sr * right0.z + cr * up0.z };
    const v3 t = unit(d.az, d.el);
    const float xc = dot(t, right), yc = dot(t, up), zc = dot(t, fwd);
    const float n = sqrtf(xc * xc + yc * yc);
    out->ex = n > 1e-6f ? xc / n : 1.f;
    out->ey = n > 1e-6f ? -yc / n : 0.f;
    out->off_deg = acosf(zc > 1.f ? 1.f : zc < -1.f ? -1.f : zc) / RAD;
    /* past ~84 degrees off the axis the pixel runs away; the arrow takes over long before */
    out->front = zc > 0.1f;
    out->x = out->front ? (float)c->w / 2.f + c->focal * xc / zc : 0.f;
    out->y = out->front ? (float)c->h / 2.f - c->focal * yc / zc : 0.f;
}
