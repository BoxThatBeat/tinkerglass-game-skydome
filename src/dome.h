// SPDX-License-Identifier: AGPL-3.0-or-later
/* Directions on a sphere at infinity, seen by a camera that only turns: no position anywhere. */
#ifndef SKY_DOME_H
#define SKY_DOME_H

/* Degrees, as tg_hub_imu_ypr gives them: yaw + right, pitch + up, roll + right side down. */
typedef struct { float yaw, pitch, roll; } dome_att;
/* Degrees: az + right of the reference yaw, el + above the horizon. */
typedef struct { float az, el; } dome_dir;
/* tilt: degrees the camera's axis lies above the attitude's (an aircraft's camera is mounted tilted up).
 * fisheye: the angle off the axis grows evenly with the distance from the centre, as a wide-angle camera's
 * picture roughly does; focal is then pixels per radian. */
typedef struct { int w, h; float focal, tilt; int fisheye; } dome_cam;

typedef struct {
    int front;          /* 1: before the camera, x and y are its pixel (may lie outside the screen) */
    float x, y;
    float ex, ey;       /* unit vector on the screen from the centre towards it; also when behind */
    float off_deg;      /* angle between the camera's axis and the direction */
} dome_proj;

dome_cam dome_camera(int w, int h, float hfov_deg);
/* A wide-angle camera whose picture is picture_w pixels wide in the middle of the screen and covers hfov_deg. */
dome_cam dome_camera_wide(int w, int h, int picture_w, float hfov_deg, float tilt_deg);
/* Where the camera's axis points. */
dome_dir dome_view(const dome_cam *c, const dome_att *a);
void dome_project(const dome_cam *c, const dome_att *a, dome_dir d, dome_proj *out);
/* Angle between two directions, 0..180. */
float dome_angle(dome_dir a, dome_dir b);
/* Pixels from the screen's centre that `deg` off the axis comes to. */
float dome_radius_px(const dome_cam *c, float deg);

#endif
