// Pookoo C++ — scene graph, camera, lights and the scene-level sky/environment contract.
#pragma once

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"
#include "pookoo/math.hpp"

namespace pookoo {

struct Node {
    explicit Node(const std::string& n = "node");
    virtual ~Node() = default;

    std::string name;
    Vec3 position{0, 0, 0};
    Vec3 rotation{0, 0, 0}; // Euler YXZ, radians (used when hasQuaternion is false)
    Quat quaternion{0, 0, 0, 1};
    bool hasQuaternion = false;
    Vec3 scale{1, 1, 1};
    bool visible = true;
    Node* parent = nullptr;
    std::vector<Node*> children;
    Mat4 matrix = m4Identity();
    Mat4 matrixWorld = m4Identity();

    Node* add(Node* child);
    Node* remove(Node* child);
    Node* setPosition(float x, float y, float z);
    Node* setPosition(const Vec3& p) { return setPosition(p.x, p.y, p.z); }
    Node* setRotation(float x, float y, float z);
    Node* setQuaternion(float x, float y, float z, float w);
    Node* setQuaternion(const Quat& q) { return setQuaternion(q.x, q.y, q.z, q.w); }
    Node* setScale(float x, float y, float z);
    Node* setScale(float uniform) { return setScale(uniform, uniform, uniform); }

    void updateMatrix();
    void updateWorld(const Mat4* parentMatrix = nullptr);
    void traverse(const std::function<void(Node*)>& fn);
    Node* find(const std::string& n);
};

struct Mesh : Node {
    Mesh(Geometry* geometry, Material* material, const std::string& name = "mesh",
         bool castShadow = true, bool receiveShadow = true, bool dynamic = false,
         bool frustumCulling = true);

    Geometry* geometry = nullptr;
    Material* material = nullptr;
    bool castShadow = true;
    bool receiveShadow = true;
    bool dynamic = false;
    bool frustumCulling = true;
    float sortBias = 0.0f;
};

struct PerspectiveCamera {
    Vec3 position{8, 4, 14};
    Vec3 target{0, 3, 0};
    Vec3 up{0, 1, 0};
    float fovY = 42.0f;
    float near = 0.3f;
    float far = 24000.0f;
    float aspect = 16.0f / 9.0f;
    Mat4 view = m4Identity();
    Mat4 proj = m4Identity();
    Mat4 viewProj = m4Identity();
    Mat4 invViewProj = m4Identity();
    Vec3 forward{0, 0, -1};
    Vec3 right{1, 0, 0};
    Vec3 camUp{0, 1, 0};
    // Optional explicit view direction. The renderer derives the view rotation
    // from this vector instead of subtracting two large world positions, which
    // keeps the background from shimmering when the camera sits tens of
    // kilometres above the origin.
    Vec3 viewForward{0, 0, -1};
    bool hasViewForward = false;

    PerspectiveCamera& setPose(const Vec3& position_, const Vec3& target_, float fovY_);
    PerspectiveCamera& setPose(const Vec3& position_, const Vec3& target_) { return setPose(position_, target_, fovY); }
    PerspectiveCamera& setViewForward(const Vec3& forward_);
    PerspectiveCamera& clearViewForward() { hasViewForward = false; return *this; }
    PerspectiveCamera& update(float aspect_ = -1.0f);
};

/** All colour values in Sky use linear RGB. */
struct Sky {
    float azimuth = 0.04f;
    float elevation = 8.5f;
    bool hasSunDirection = false;
    Vec3 sunDirectionValue{0, 0, -1};
    Vec3 sunColor{1.0f, 0.76f, 0.55f};
    float directIntensity = 8.0f;
    float skyIntensity = 1.85f;
    float mieScale = 0.55f;
    float rayleighScale = 1.25f;
    float mieG = 0.79f;
    float sunAngularRadius = 0.0062f;
    float sunDiskScale = 1.0f;
    float sunDiskIntensity = 90.0f;
    float cloudCoverage = 0.42f;
    float cloudDensity = 0.85f;
    float cloudAltitude = 2300.0f;
    float cloudThickness = 1700.0f;
    float cloudSpeed = 0.004f;
    float cloudScale = 0.72f;
    float cloudDetail = 0.68f;
    float cirrus = 0.42f;
    float cloudBias = 0.0f;
    Vec3 cloudSunTint{1.0f, 0.58f, 0.36f};
    Vec3 cloudShade{0.20f, 0.24f, 0.38f};
    float horizonHaze = 1.0f;
    float starIntensity = 0.0f;
    Vec2 cloudOffset{0, 0};

    Vec3 updateSunDirection();
    Vec3 sunDir();
    std::string key() const;
};

struct Fog {
    float density = 0.00034f;
    float heightFalloff = 0.0028f;
    float baseHeight = 0.0f;
    float maxOpacity = 0.92f;
    float sunScatter = 1.15f;
    Vec3 color{0.62f, 0.68f, 0.78f};
};

struct PointLight {
    std::string name;
    Vec3 position{0, 10, 0};
    Vec3 color{1, 1, 1};
    float intensity = 1.0f;
    float radius = 30.0f;
};

struct PostSettings {
    float exposure = 0.96f;
    float bloomThreshold = 1.0f;
    float bloomKnee = 0.55f;
    float bloomIntensity = 0.72f;
    float saturation = 1.1f;
    float contrast = 0.22f;
    float vignette = 0.25f;
    float grain = 0.016f;
    float chromaticAberration = 0.0008f;
    float sharpen = 0.0f;
};

/** CPU-side instance data for a soft-particle system (18 floats per particle). */
struct FxSystem {
    std::string name = "fx";
    std::vector<float> instances;
    int count = 0;
    bool dynamic = false;
    int padCount = 0;
};

struct Scene {
    explicit Scene(const std::string& n = "scene");

    std::string name;
    Node root;
    PerspectiveCamera camera;
    Sky sky;
    Fog fog;
    std::vector<PointLight> pointLights;
    PostSettings post;
    float time = 0.0f;
    bool autoShadow = true;
    bool hasShadowBounds = false;
    Bounds shadowBounds;
    float shadowPadXZ = 64.0f;
    float shadowPadY = 10.0f;
    std::vector<FxSystem*> fx;
    std::function<void(float, float)> onUpdate;
    TextureAsset* terrainMap = nullptr;
    Vec4 terrainMapTransform{0, 0, 0, 0};
    Vec4 terrainMapRange{0, 0, 0, 0};
    Vec4 misc{0, 0, 0, 0};
    std::unordered_map<std::string, void*> userData;

    Scene& add(Node* item);
    Scene& addPointLight(const PointLight& light);
    std::vector<Mesh*> meshes();
    void updateWorld();
    Bounds computeCasterBounds();

    template <typename T>
    T* userDataAs(const std::string& key) {
        auto it = userData.find(key);
        return it == userData.end() ? nullptr : static_cast<T*>(it->second);
    }
    template <typename T>
    const T* userDataAs(const std::string& key) const {
        auto it = userData.find(key);
        return it == userData.end() ? nullptr : static_cast<const T*>(it->second);
    }
};

/** A useful orbit-camera helper shared by the demo shell and custom scenes. */
struct OrbitRig {
    Vec3 target{0, 20, 0};
    float distance = 60.0f;
    float yaw = 0.4f;
    float pitch = 0.25f;
    float fovY = 42.0f;
    float minDistance = 5.0f;
    float maxDistance = 220.0f;
    float minPitch = 0.02f;
    float maxPitch = 1.45f;

    PerspectiveCamera& apply(PerspectiveCamera& camera) const;
};

} // namespace pookoo
