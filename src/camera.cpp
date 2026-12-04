#include "camera.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

namespace {

constexpr float kDegreesPerPixel = 0.12f;

// anything past about 89 degrees and the view matrix flips over, because the
// forward vector lines up with the world up vector and the cross product that
// builds the right vector collapses to zero
constexpr float kMaxPitch = 89.0f;

constexpr glm::vec3 kWorldUp{0.0f, 1.0f, 0.0f};

bool keyDown(GLFWwindow* window, int key) {
    return glfwGetKey(window, key) == GLFW_PRESS;
}

} // namespace

glm::vec3 Camera::forward() const {
    const float yaw   = glm::radians(yawDegrees_);
    const float pitch = glm::radians(pitchDegrees_);
    return glm::normalize(glm::vec3{
        std::cos(yaw) * std::cos(pitch),
        std::sin(pitch),
        std::sin(yaw) * std::cos(pitch),
    });
}

void Camera::update(GLFWwindow* window, float deltaSeconds) {
    // ---- looking --------------------------------------------------------
    const bool rightHeld =
        glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;

    double mouseX = 0.0, mouseY = 0.0;
    glfwGetCursorPos(window, &mouseX, &mouseY);

    if (rightHeld && !looking_) {
        // first frame of the drag: seed the previous position, otherwise the
        // view snaps by however far the cursor moved since we last looked
        looking_ = true;
        lastX_   = mouseX;
        lastY_   = mouseY;
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    } else if (!rightHeld && looking_) {
        looking_ = false;
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }

    if (looking_) {
        const float dx = static_cast<float>(mouseX - lastX_);
        const float dy = static_cast<float>(mouseY - lastY_);
        lastX_ = mouseX;
        lastY_ = mouseY;

        yawDegrees_   += dx * kDegreesPerPixel;
        pitchDegrees_ -= dy * kDegreesPerPixel; // screen y grows downward
        pitchDegrees_  = std::clamp(pitchDegrees_, -kMaxPitch, kMaxPitch);
    }

    // ---- moving ---------------------------------------------------------
    const glm::vec3 fwd   = forward();
    const glm::vec3 right = glm::normalize(glm::cross(fwd, kWorldUp));

    glm::vec3 wish{0.0f};
    if (keyDown(window, GLFW_KEY_W)) wish += fwd;
    if (keyDown(window, GLFW_KEY_S)) wish -= fwd;
    if (keyDown(window, GLFW_KEY_D)) wish += right;
    if (keyDown(window, GLFW_KEY_A)) wish -= right;
    if (keyDown(window, GLFW_KEY_E)) wish += kWorldUp;
    if (keyDown(window, GLFW_KEY_Q)) wish -= kWorldUp;

    // normalising stops diagonal movement being faster than straight movement,
    // and the length check keeps us away from normalising a zero vector
    if (glm::length(wish) > 0.0001f) {
        wish = glm::normalize(wish);

        float speed = metresPerSec_;
        if (keyDown(window, GLFW_KEY_LEFT_SHIFT)) speed *= 4.0f;

        // multiplying by delta is what makes movement framerate independent.
        // without it the camera flies four times faster on a 4000fps machine
        position_ += wish * speed * deltaSeconds;
    }
}

void Camera::lookFrom(const glm::vec3& position, const glm::vec3& target) {
    position_ = position;

    const glm::vec3 direction = glm::normalize(target - position);

    // the inverse of how forward() builds the direction from the angles
    yawDegrees_   = glm::degrees(std::atan2(direction.z, direction.x));
    pitchDegrees_ = glm::degrees(std::asin(std::clamp(direction.y, -1.0f, 1.0f)));
}

glm::mat4 Camera::view() const {
    return glm::lookAt(position_, position_ + forward(), kWorldUp);
}

glm::mat4 Camera::projection(float aspectRatio) const {
    // near plane at 0.1 rather than 0.001: depth precision is worst near the
    // near plane, and pushing it too close is the usual cause of z-fighting
    return glm::perspective(glm::radians(fovDegrees_), aspectRatio, 0.1f, 500.0f);
}