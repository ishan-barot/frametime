#include "frustum.h"

#include <cmath>

namespace {

glm::vec4 normalisePlane(const glm::vec4& plane) {
    // dividing by the normal's length turns the plane equation into a signed
    // distance, which is what makes the box test below work in world units
    const float length = std::sqrt(plane.x * plane.x +
                                   plane.y * plane.y +
                                   plane.z * plane.z);
    return length > 0.0f ? plane / length : plane;
}

} // namespace

void Frustum::extract(const glm::mat4& m) {
    // glm is column major, so m[column][row]. pulling a row means reaching
    // across all four columns at the same row index
    const glm::vec4 row0{m[0][0], m[1][0], m[2][0], m[3][0]};
    const glm::vec4 row1{m[0][1], m[1][1], m[2][1], m[3][1]};
    const glm::vec4 row2{m[0][2], m[1][2], m[2][2], m[3][2]};
    const glm::vec4 row3{m[0][3], m[1][3], m[2][3], m[3][3]};

    planes_[0] = normalisePlane(row3 + row0); // left
    planes_[1] = normalisePlane(row3 - row0); // right
    planes_[2] = normalisePlane(row3 + row1); // bottom
    planes_[3] = normalisePlane(row3 - row1); // top
    planes_[4] = normalisePlane(row3 + row2); // near
    planes_[5] = normalisePlane(row3 - row2); // far
}

bool Frustum::intersectsAABB(const glm::vec3& centre,
                             const glm::vec3& halfExtent) const {
    for (const glm::vec4& plane : planes_) {
        const glm::vec3 normal{plane.x, plane.y, plane.z};

        // the "positive vertex": the corner of the box furthest along the
        // plane normal. if even that corner is behind the plane, every other
        // corner is too, so the whole box is out. one dot product instead of
        // eight corner tests
        const float reach = halfExtent.x * std::abs(normal.x) +
                            halfExtent.y * std::abs(normal.y) +
                            halfExtent.z * std::abs(normal.z);

        if (glm::dot(normal, centre) + plane.w + reach < 0.0f) return false;
    }
    return true;
}