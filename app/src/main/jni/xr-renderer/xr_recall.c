// See xr_recall.h
#include <math.h>
#include <string.h>

#include "xr_recall.h"

void menuPressReset(MenuPress* m) {
    memset(m, 0, sizeof(*m));
}

int menuPressStep(MenuPress* m, int menu, int taken, int64_t nowNs) {
    if (menu && !m->down) {
        m->down = 1;
        m->since = nowNs;
        m->spent = taken;
        return MENU_NOTHING;
    }
    if (menu) {
        m->spent |= taken;
        if (!m->spent && nowNs - m->since >= MENU_LONG_NS) {
            m->spent = 1;
            return MENU_LONG;
        }
        return MENU_NOTHING;
    }
    if (m->down) {
        int spent = m->spent || taken;
        m->down = 0;
        m->spent = 0;
        return spent ? MENU_NOTHING : MENU_SHORT;
    }
    return MENU_NOTHING;
}

int pointInView(XrPosef head, XrVector3f point, float maxAngle) {
    Vec3 forward = { 0.0f, 0.0f, -1.0f };
    Vec3 f = quatRotate(head.orientation, forward);
    Vec3 d = { point.x - head.position.x, point.y - head.position.y,
               point.z - head.position.z };
    float len = sqrtf(vecDot(d, d));
    if (len < 1e-4f) {
        return 0;
    }
    return vecDot(f, d) / len >= cosf(maxAngle);
}

XrPosef recallScreenPose(XrPosef head, float distance) {
    Vec3 forward = { 0.0f, 0.0f, -1.0f };
    Vec3 up = { 0.0f, 1.0f, 0.0f };
    Vec3 f = quatRotate(head.orientation, forward);
    float flat = sqrtf(f.x * f.x + f.z * f.z);
    // Looking straight up or down has no heading: take -z
    float fx = flat > 1e-3f ? f.x / flat : 0.0f;
    float fz = flat > 1e-3f ? f.z / flat : -1.0f;
    XrPosef p;
    p.position.x = head.position.x + fx * distance;
    p.position.y = head.position.y;
    p.position.z = head.position.z + fz * distance;
    // The picture's +z faces the viewer, so it turns to the heading's reverse
    p.orientation = axisAngleQuat(up, atan2f(-fx, -fz));
    return p;
}

XrPosef kbDefaultLocal(float frameW, float frameH, float kbH, float gapFrac) {
    XrPosef p;
    memset(&p, 0, sizeof(p));
    p.orientation.w = 1.0f;
    p.position.y = -(frameH * 0.5f + frameW * gapFrac + kbH * 0.5f);
    p.position.z = 0.05f;
    return p;
}
