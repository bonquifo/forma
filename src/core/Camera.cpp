#include "Camera.h"
#include <QJsonArray>

namespace forma {

Vec3 Camera::forward() const {
    double y = yaw * kDeg, p = pitch * kDeg;
    // Eye sits at target - forward*distance.  pitch > 0 looks down onto the XY plane.
    return normalize(Vec3{-std::cos(p) * std::cos(y), -std::cos(p) * std::sin(y), -std::sin(p)});
}
Vec3 Camera::right() const {
    Vec3 f = forward();
    Vec3 r = cross(f, Vec3{0, 0, 1});
    if (length2(r) < 1e-12) {
        double y = yaw * kDeg;
        r = Vec3{std::sin(y), -std::cos(y), 0};
    }
    return normalize(r);
}
Vec3 Camera::up() const { return normalize(cross(right(), forward())); }

double Camera::orthoHalfHeight() const { return distance * std::tan(fovY * 0.5 * kDeg); }

void Camera::orbit(double dYawDeg, double dPitchDeg) {
    yaw = wrapDegrees(yaw + dYawDeg);
    pitch = clampd(pitch + dPitchDeg, -89.9, 89.9);
}

void Camera::pan(double dx, double dy) { target += right() * dx + up() * dy; }

void Camera::dolly(double factor) { distance = clampd(distance * factor, 0.05, 1.0e6); }

void Camera::fit(const Vec3& center, double radius, double aspect) {
    target = center;
    radius = std::max(radius, 0.5);
    double halfV = fovY * 0.5 * kDeg;
    double halfH = std::atan(std::tan(halfV) * std::max(aspect, 1e-3));
    double half = std::min(halfV, halfH);
    distance = radius / std::sin(half) * 1.02;
}

void Camera::lookAlong(const Vec3& d) {
    Vec3 f = normalize(d);
    pitch = clampd(std::asin(clampd(-f.z, -1, 1)) / kDeg, -89.9, 89.9);
    if (std::abs(f.x) > 1e-6 || std::abs(f.y) > 1e-6) yaw = std::atan2(-f.y, -f.x) / kDeg;
    else yaw = f.z < 0 ? -90.0 : 90.0;   // plan views: +X right, +Y up (top) / +Y down (bottom)
}

Mat4f Camera::viewMatrix(const Vec3& origin) const {
    Vec3 f = forward(), r = right(), u = up();
    Vec3 e = eye() - origin;
    Mat4f m;
    // column-major
    m.m[0] = float(r.x); m.m[4] = float(r.y); m.m[8] = float(r.z);  m.m[12] = float(-dot(r, e));
    m.m[1] = float(u.x); m.m[5] = float(u.y); m.m[9] = float(u.z);  m.m[13] = float(-dot(u, e));
    m.m[2] = float(-f.x); m.m[6] = float(-f.y); m.m[10] = float(-f.z); m.m[14] = float(dot(f, e));
    m.m[3] = 0; m.m[7] = 0; m.m[11] = 0; m.m[15] = 1;
    return m;
}

Mat4f Camera::projMatrix(double aspect, double n, double f, bool clipYUp, bool zeroToOne) const {
    Mat4f m;
    for (float& v : m.m) v = 0;
    double ySign = clipYUp ? 1.0 : -1.0;
    if (orthographic) {
        double h = orthoHalfHeight(), w = h * aspect;
        m.m[0] = float(1.0 / w);
        m.m[5] = float(ySign / h);
        if (zeroToOne) { m.m[10] = float(-1.0 / (f - n)); m.m[14] = float(-n / (f - n)); }
        else { m.m[10] = float(-2.0 / (f - n)); m.m[14] = float(-(f + n) / (f - n)); }
        m.m[15] = 1;
    } else {
        double t = 1.0 / std::tan(fovY * 0.5 * kDeg);
        m.m[0] = float(t / aspect);
        m.m[5] = float(ySign * t);
        if (zeroToOne) { m.m[10] = float(f / (n - f)); m.m[14] = float(n * f / (n - f)); }
        else { m.m[10] = float((f + n) / (n - f)); m.m[14] = float(2 * f * n / (n - f)); }
        m.m[11] = -1;
    }
    return m;
}

void Camera::ray(double nx, double ny, double aspect, Vec3& o, Vec3& d) const {
    Vec3 f = forward(), r = right(), u = up();
    if (orthographic) {
        double h = orthoHalfHeight(), w = h * aspect;
        o = eye() + r * (nx * w) + u * (ny * h);
        d = f;
    } else {
        double t = std::tan(fovY * 0.5 * kDeg);
        o = eye();
        d = normalize(f + r * (nx * t * aspect) + u * (ny * t));
    }
}

QJsonObject Camera::toJson() const {
    return QJsonObject{{"target", QJsonArray{target.x, target.y, target.z}}, {"distance", distance}, {"yaw", yaw},
                       {"pitch", pitch}, {"orthographic", orthographic}, {"fovY", fovY}};
}

Camera Camera::fromJson(const QJsonObject& o) {
    Camera c;
    auto t = o.value("target").toArray();
    if (t.size() == 3) c.target = {t[0].toDouble(), t[1].toDouble(), t[2].toDouble()};
    c.distance = clampd(o.value("distance").toDouble(30), 0.05, 1e6);
    c.yaw = o.value("yaw").toDouble(-45);
    c.pitch = clampd(o.value("pitch").toDouble(25), -89.9, 89.9);
    c.orthographic = o.value("orthographic").toBool(false);
    c.fovY = clampd(o.value("fovY").toDouble(30), 5, 120);
    return c;
}

Camera lerpCamera(const Camera& a, const Camera& b, double t) {
    Camera c = b;
    c.target = lerp(a.target, b.target, t);
    c.distance = std::exp(std::log(a.distance) * (1 - t) + std::log(b.distance) * t);
    double dy = wrapDegrees(b.yaw - a.yaw);
    c.yaw = wrapDegrees(a.yaw + dy * t);
    c.pitch = a.pitch + (b.pitch - a.pitch) * t;
    c.fovY = a.fovY + (b.fovY - a.fovY) * t;
    c.orthographic = t < 0.5 ? a.orthographic : b.orthographic;
    return c;
}

} // namespace forma
