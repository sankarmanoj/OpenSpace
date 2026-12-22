#include "pookoo/scene.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

namespace pookoo {

Node::Node(const std::string& n) : name(n) {}

Node* Node::add(Node* child) {
    if (!child) return this;
    if (child->parent) child->parent->remove(child);
    child->parent = this;
    children.push_back(child);
    return child;
}

Node* Node::remove(Node* child) {
    auto it = std::find(children.begin(), children.end(), child);
    if (it != children.end()) {
        children.erase(it);
        child->parent = nullptr;
    }
    return child;
}

Node* Node::setPosition(float x, float y, float z) { position = {x, y, z}; return this; }
Node* Node::setRotation(float x, float y, float z) { rotation = {x, y, z}; hasQuaternion = false; return this; }
Node* Node::setQuaternion(float x, float y, float z, float w) {
    quaternion = {x, y, z, w};
    hasQuaternion = true;
    return this;
}
Node* Node::setScale(float x, float y, float z) { scale = {x, y, z}; return this; }

void Node::updateMatrix() {
    Mat4 m = m4Translation(position.x, position.y, position.z);
    if (hasQuaternion) {
        m = m4Multiply(m, m4FromQuat(quaternion));
    } else {
        if (rotation.y) m = m4Multiply(m, m4RotationY(rotation.y));
        if (rotation.x) m = m4Multiply(m, m4RotationX(rotation.x));
        if (rotation.z) m = m4Multiply(m, m4RotationZ(rotation.z));
    }
    if (scale.x != 1 || scale.y != 1 || scale.z != 1) {
        m = m4Multiply(m, m4Scaling(scale.x, scale.y, scale.z));
    }
    matrix = m;
}

void Node::updateWorld(const Mat4* parentMatrix) {
    updateMatrix();
    matrixWorld = parentMatrix ? m4Multiply(*parentMatrix, matrix) : matrix;
    for (Node* c : children) c->updateWorld(&matrixWorld);
}

void Node::traverse(const std::function<void(Node*)>& fn) {
    fn(this);
    // Copy the child list so callbacks may safely detach nodes while walking.
    std::vector<Node*> snapshot = children;
    for (Node* c : snapshot) c->traverse(fn);
}

Node* Node::find(const std::string& n) {
    if (name == n) return this;
    for (Node* c : children) {
        if (Node* found = c->find(n)) return found;
    }
    return nullptr;
}

Mesh::Mesh(Geometry* geometry_, Material* material_, const std::string& n,
           bool castShadow_, bool receiveShadow_, bool dynamic_, bool frustumCulling_)
    : Node(n), geometry(geometry_), material(material_),
      castShadow(castShadow_), receiveShadow(receiveShadow_), dynamic(dynamic_),
      frustumCulling(frustumCulling_) {}

PerspectiveCamera& PerspectiveCamera::setPose(const Vec3& position_, const Vec3& target_, float fovY_) {
    position = position_;
    target = target_;
    fovY = fovY_;
    hasViewForward = false;
    return *this;
}

PerspectiveCamera& PerspectiveCamera::setViewForward(const Vec3& forward_) {
    if (v3Len(forward_) > 1e-8f) {
        viewForward = v3Normalize(forward_);
        hasViewForward = true;
    }
    return *this;
}

PerspectiveCamera& PerspectiveCamera::update(float aspect_) {
    if (aspect_ > 0.0f) aspect = aspect_;
    if (hasViewForward) {
        // Build the view rotation from the explicitly supplied direction.
        // position-target subtraction at orbital altitudes is quantized by the
        // float precision of the two ~40 km world coordinates, which makes the
        // derived orientation (and the star field using it) twitch.
        forward = viewForward;
        right = v3Normalize(v3Cross(forward, up));
        if (v3Len(right) < 1e-5f) {
            right = v3Normalize(v3Cross(Vec3{0.0f, 0.0f, 1.0f}, v3Scale(forward, -1.0f)));
        }
        camUp = v3Cross(right, forward);
        const Vec3 back = v3Scale(forward, -1.0f);
        view = Mat4{};
        view.m = {
            right.x, camUp.x, back.x, 0,
            right.y, camUp.y, back.y, 0,
            right.z, camUp.z, back.z, 0,
            -v3Dot(right, position), -v3Dot(camUp, position), -v3Dot(back, position), 1,
        };
    } else {
        view = m4LookAt(position, target, up);
        forward = v3Normalize(target - position);
        right = v3Normalize(v3Cross(forward, up));
        camUp = v3Cross(right, forward);
    }
    proj = m4Perspective(fovY * DEG, aspect, near, far);
    viewProj = m4Multiply(proj, view);
    invViewProj = m4Invert(viewProj);
    return *this;
}

Vec3 Sky::updateSunDirection() {
    if (hasSunDirection) return sunDirectionValue;
    const float el = elevation * DEG;
    const float az = azimuth;
    sunDirectionValue = v3Normalize({std::sin(az) * std::cos(el), std::sin(el), -std::cos(az) * std::cos(el)});
    return sunDirectionValue;
}

Vec3 Sky::sunDir() {
    if (hasSunDirection) return v3Normalize(sunDirectionValue);
    return updateSunDirection();
}

std::string Sky::key() const {
    char buf[512];
    std::snprintf(buf, sizeof(buf),
                  "%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|%.6f|"
                  "%.6f,%.6f,%.6f|%.6f,%.6f,%.6f|%.6f,%.6f,%.6f",
                  azimuth, elevation, directIntensity, skyIntensity, mieScale, rayleighScale,
                  mieG, cloudCoverage, cloudDensity, cloudAltitude, cloudSpeed, cloudScale,
                  cloudDetail, cirrus, cloudBias, sunDiskScale, sunDiskIntensity, sunAngularRadius,
                  horizonHaze, starIntensity,
                  sunColor.x, sunColor.y, sunColor.z,
                  cloudSunTint.x, cloudSunTint.y, cloudSunTint.z,
                  cloudShade.x, cloudShade.y, cloudShade.z);
    return std::string(buf);
}

Scene::Scene(const std::string& n) : name(n), root("root") {}

Scene& Scene::add(Node* item) {
    if (item) root.add(item);
    return *this;
}

Scene& Scene::addPointLight(const PointLight& light) {
    if (pointLights.size() >= 4) {
        std::printf("[Pookoo] Only four point lights are supported; ignoring %s\n", light.name.c_str());
        return *this;
    }
    PointLight l = light;
    if (l.name.empty()) l.name = "point-" + std::to_string(pointLights.size());
    pointLights.push_back(l);
    return *this;
}

std::vector<Mesh*> Scene::meshes() {
    std::vector<Mesh*> out;
    root.traverse([&](Node* n) {
        Mesh* mesh = dynamic_cast<Mesh*>(n);
        if (!mesh || !mesh->visible) return;
        for (Node* p = mesh->parent; p; p = p->parent) {
            if (!p->visible) return;
        }
        out.push_back(mesh);
    });
    return out;
}

void Scene::updateWorld() {
    root.updateWorld(nullptr);
}

Bounds Scene::computeCasterBounds() {
    if (hasShadowBounds) return shadowBounds;
    Bounds b;
    bool any = false;
    for (Mesh* mesh : meshes()) {
        if (!mesh->castShadow || !mesh->geometry || !mesh->geometry->hasBounds) continue;
        any = true;
        const Bounds& gb = mesh->geometry->bounds;
        for (int i = 0; i < 8; i++) {
            const Vec3 c{
                (i & 1) ? gb.max.x : gb.min.x,
                (i & 2) ? gb.max.y : gb.min.y,
                (i & 4) ? gb.max.z : gb.min.z,
            };
            const Vec3 p = m4TransformPoint(mesh->matrixWorld, c);
            for (int k = 0; k < 3; k++) {
                if (p[k] < b.min[k]) b.min[k] = p[k];
                if (p[k] > b.max[k]) b.max[k] = p[k];
            }
        }
    }
    if (!any) {
        b.min = {-80, 0, -80};
        b.max = {80, 100, 80};
    }
    shadowBounds = b;
    hasShadowBounds = true;
    return shadowBounds;
}

PerspectiveCamera& OrbitRig::apply(PerspectiveCamera& camera) const {
    const float cp = std::cos(pitch);
    const Vec3 pos{
        target.x + std::sin(yaw) * cp * distance,
        target.y + std::sin(pitch) * distance,
        target.z + std::cos(yaw) * cp * distance,
    };
    camera.setPose(pos, target, fovY);
    camera.setViewForward({-std::sin(yaw) * cp, -std::sin(pitch), -std::cos(yaw) * cp});
    return camera;
}

} // namespace pookoo
