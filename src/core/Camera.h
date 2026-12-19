// Camera model (double precision, Å).  Z is up in world space.
#pragma once
#include "Math.h"
#include <QJsonObject>

namespace forma {

struct Camera {
    Vec3 target{0, 0, 0};
    double distance = 30.0;          // eye–target distance, Å
    double yaw = -45.0;              // degrees about world Z (turntable)
    double pitch = 25.0;             // degrees above the XY plane
    bool orthographic = false;
    double fovY = 30.0;              // degrees (perspective)

    Vec3 forward() const;            // unit, eye → target
    Vec3 right() const;
    Vec3 up() const;
    Vec3 eye() const { return target - forward() * distance; }
    double orthoHalfHeight() const;  // world half-height of the ortho frustum matching the perspective framing

    void orbit(double dYawDeg, double dPitchDeg);
    void pan(double dxWorld, double dyWorld);
    void dolly(double factor);       // distance *= factor (clamped)
    void fit(const Vec3& center, double radius, double aspect);
    void lookAlong(const Vec3& dirEyeToTarget); // snap to an axis/direction

    /// View matrix relative to a render origin (camera-relative GPU data).
    Mat4f viewMatrix(const Vec3& origin) const;
    Mat4f projMatrix(double aspect, double nearZ, double farZ, bool clipYUp = true, bool depthZeroToOne = true) const;
    /// World-space ray through normalised device coordinates (x,y in [-1,1], y up).
    void ray(double ndcX, double ndcY, double aspect, Vec3& origin, Vec3& dir) const;

    QJsonObject toJson() const;
    static Camera fromJson(const QJsonObject& o);
    bool operator==(const Camera&) const = default;
};

Camera lerpCamera(const Camera& a, const Camera& b, double t);

} // namespace forma
