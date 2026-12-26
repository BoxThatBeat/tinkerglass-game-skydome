// SPDX-License-Identifier: AGPL-3.0-or-later
/* Directions on a sphere at infinity, seen by a camera that only turns: no position anywhere. */
#ifndef SKY_DOME_H
#define SKY_DOME_H

/* Degrees, as tg_hub_imu_ypr gives them: yaw + right, pitch + up, roll + right side down. */
typedef struct { float yaw, pitch, roll; } dome_att;
/* Degrees: az + right of the reference yaw, el + above the horizon. */
typedef struct { float az, el; } dome_dir;
typedef struct { int w, h; float focal; } dome_cam;

typedef struct {
    int front;          /* 1: before the camera, x and y are its pixel (may lie outside the screen) */
    float x, y;
    float ex, ey;       /* unit vector on the screen from the centre towards it; also when behind */
    float off_deg;      /* angle between the camera's axis and the direction */
} dome_proj;

dome_cam dome_camera(int w, int h, float hfov_deg);
void dome_project(const dome_cam *c, const dome_att *a, dome_dir d, dome_proj *out);
/* Angle between two directions, 0..180. */
float dome_angle(dome_dir a, dome_dir b);
/* Pixels from the screen's centre that `deg` off the axis comes to. */
float dome_radius_px(const dome_cam *c, float deg);

#endif
