#pragma once

#include <array>

#include <glm/glm.hpp>

// the six planes that bound what the camera can see.
//
// a plane is stored as (nx, ny, nz, d) where the normal points INWARD, so a
// point is inside the plane when dot(normal, point) + d >= 0. a box is outside
// the frustum the moment it is fully behind any one plane
class Frustum {
public:
    // pulled straight out of the combined view-projection matrix. the trick
    // is that each plane is a sum or difference of two rows of that matrix,
    // which falls out of the clip-space inequalities -w <= x,y,z <= w
    void extract(const glm::mat4& viewProjection);

    // axis-aligned box test. returns false only when the box is definitely
    // outside, so a few boxes near the edges get drawn unnecessarily. that is
    // the right trade: the test is cheap and a false positive costs one object
    bool intersectsAABB(const glm::vec3& centre, const glm::vec3& halfExtent) const;

private:
    std::array<glm::vec4, 6> planes_{};
};