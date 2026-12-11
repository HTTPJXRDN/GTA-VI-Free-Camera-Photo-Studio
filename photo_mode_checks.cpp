#include "camera_geometry.h"
#include "photo_ui_input.h"

#include <cstdio>

using namespace photo_mode;

namespace {

bool same(Vector a, Vector b) {
    const Vector delta = a - b;
    return dot(delta, delta) < 1e-8;
}

}  // namespace

int main() {
    PhotoUiInput ui;
    if (ui.capture_dpad(false, false) || ui.capture_dpad(true, false) || ui.capture_dpad(true, false)
        || !ui.capture_dpad(false, false) || !ui.capture_dpad(false, false)
        || ui.capture_dpad(true, false) || ui.capture_dpad(false, false)) {
        std::fputs("Photo Studio D-pad must change modes on Y release\n", stderr);
        return 1;
    }
    ui = {};
    if (ui.capture_dpad(true, false) || ui.capture_dpad(false, false)
        || ui.capture_dpad(true, false) || ui.capture_dpad(true, true) || ui.capture_dpad(false, false)) {
        std::fputs("Entering or locking Photo Studio with Y held must not toggle its D-pad mode\n", stderr);
        return 1;
    }

    const double gentle_input = axis_response(0.25, 0.12);
    if (axis_response(0.08, 0.12) != 0.0 || gentle_input <= 0.0 || gentle_input >= 0.08
        || axis_response(-0.25, 0.12) != -gentle_input || axis_response(1.0, 0.12) != 1.0) {
        std::fputs("The controller curve lost its dead zone, fine control, or full deflection\n", stderr);
        return 1;
    }
    const Basis level{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const Vector initial{-992.25, 1536.125, 6.5};
    const auto packed = PackedPosition::pack(initial);
    if (!packed || !same(packed->world(), initial)) {
        std::fputs("Packed position did not round trip\n", stderr);
        return 1;
    }

    FreeCamera camera(initial, level);
    Basis view = level;
    for (int frame = 0; frame < 18; ++frame) {
        view = camera.advance(level, {{}, 0.5, 1.0, 0.0}, 0.1, 1.0);
    }
    if (!same(camera.position(), initial) || !view.is_rotation() || view.forward.z <= 0.5
        || view.forward.y >= 0.0) {
        std::fputs("The lens did not rotate independently through the vertical angle\n", stderr);
        return 1;
    }
    camera.advance(level, {{0, 1, 0}, 0, 0, 0}, 0.1, 1.0);
    camera.advance(level, {{1, 0, 0}, 0, 0, 0}, 0.1, 0.5);
    camera.advance(level, {{0, 0, -1}, 0, 0, 0}, 0.1, 1.0);
    const Vector expected = initial + view.forward * 0.6 + view.right * 0.2 + Vector{0, 0, -0.26};
    if (!same(camera.position(), expected)) {
        std::fputs("View-relative travel or world-relative elevation was incorrect\n", stderr);
        return 1;
    }
    camera.advance(level, {{}, 0, 0, 1}, 0.1, 1);
    if (!same(camera.position(), expected) || camera.fov(45) >= 45) {
        std::fputs("Zoom changed the position or failed to narrow the field of view\n", stderr);
        return 1;
    }
    const Basis rolled = camera.advance(level, {{}, 0, 0, 0, 1}, 0.1, 1);
    if (!same(rolled.forward, view.forward) || same(rolled.right, view.right)
        || !rolled.is_rotation() || !same(camera.position(), expected)) {
        std::fputs("Roll changed the camera's heading or position\n", stderr);
        return 1;
    }
    camera = FreeCamera(initial, level);
    if (!same(camera.position(), initial) || camera.fov(45) != 45) {
        std::fputs("Reset did not restore the native lens and field of view\n", stderr);
        return 1;
    }
}
