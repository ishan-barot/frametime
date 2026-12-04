#pragma once

#include <glm/glm.hpp>

struct GLFWwindow;

// a fly camera. hold right mouse to look, wasd to move, q and e for down and
// up, shift to go faster. right mouse rather than a captured cursor so you can
// still alt-tab to the editor without fighting the window
class Camera {
public:
    void update(GLFWwindow* window, float deltaSeconds);

    glm::mat4 view() const;
    glm::mat4 projection(float aspectRatio) const;

    glm::vec3 position() const { return position_; }

    // used by the benchmark to put the camera on a fixed path. the yaw and
    // pitch are derived so the camera looks straight at the target
    void lookFrom(const glm::vec3& position, const glm::vec3& target);
    glm::vec3 forward() const;

private:
    // starts back and above the grid so the whole scene is in frame
    glm::vec3 position_{0.0f, 70.0f, 170.0f};

    // yaw starts at -90 so the camera looks down -z, which is the direction
    // opengl treats as "into the screen"
    float yawDegrees_   = -90.0f;
    float pitchDegrees_ = -22.0f;

    float fovDegrees_   = 60.0f;
    float metresPerSec_ = 30.0f;

    bool   looking_ = false;
    double lastX_   = 0.0;
    double lastY_   = 0.0;
};