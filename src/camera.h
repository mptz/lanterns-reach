#pragma once
// 6DOF free-fly camera. Authoritative position is f64 (WorldPos); motion
// integrates in f64. The render view is built around the camera at the f32
// origin, so the view matrix is rotation only.

#include "coords.h"

#include <glm/mat4x4.hpp>

struct CameraInput {
    double forward = 0.0;  // +W / -S
    double right = 0.0;    // +D / -A
    double up = 0.0;       // +C / -V (camera up; input/vertical-movement)
    double yawDelta = 0.0;    // radians
    double pitchDelta = 0.0;  // radians
    bool fast = false;        // Caps Lock (physical key) or Right Ctrl
};

class Camera {
public:
    WorldPos position{};
    double yaw = 0.0;    // about world +z; 0 looks along +x (east)
    double pitch = 0.0;  // about camera right; + looks up
    // Free flight's speed, a multiple of the default (v0.2.34: F3's
    // movement tab, 1 to kMaxSpeedScale, for assessing terrain at speed).
    double speedScale = 1.0;
    static constexpr double kMaxSpeedScale = 10.0;
    static double baseSpeed(bool fast);  // units a second at a speed scale of 1

    void update(const CameraInput& in, double dt);
    void lookAt(const WorldPos& target);
    // ?: a random (x, y), uniform within ±this of the origin: the world's
    // bounds.
    static constexpr double kTeleportReach = 1e9;
    // L: set down with the eye this far above the ground (5 feet at
    // `world/voxel-scale`, until a player has one).
    static constexpr double kEyeHeight = 5.0;

    glm::dvec3 forward() const;
    glm::dvec3 right() const;
    glm::dvec3 up() const;  // right × forward: perpendicular to the look direction

    // World (z-up RH) -> view basis (x right, y down, z forward). That basis
    // is also right-handed, so this is a proper rotation (no axis flip) and
    // triangle winding is preserved — see attic/build-notes-v0.1.md (frontFace).
    glm::mat4 view() const;
    static glm::mat4 projection(float fovY, float aspect, float zNear);  // reverse-Z, infinite far plane

    // Near plane: 0.05 units (0.6" at `world/voxel-scale`'s foot), close enough that a face the
    // player stands against isn't clipped (v0.1 build choice). No far plane:
    // reverse-Z with an infinite far plane (v0.2.12, terrain reaching 2¹⁷).
    static constexpr float kNear = 0.05f;
    static constexpr float kFovY = 1.2f;  // vertical FOV, ~69°: a common desktop default; chosen by eye
};
