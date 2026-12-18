#include "game/common/part_map.hpp"

#include "pookoo/geometry.hpp"

namespace game {

using namespace pookoo;

MeshBuilder& PartMap::get(Material* material) {
    for (auto& [key, builder] : parts_) {
        if (key == material) return *builder;
    }
    const std::string name = material ? material->name : std::string("material");
    auto builder = std::make_unique<MeshBuilder>(name);
    MeshBuilder& ref = *builder;
    parts_.emplace_back(material, std::move(builder));
    return ref;
}

std::vector<Mesh*> PartMap::finish(Node* container, const Vec3& base, const std::string& prefix,
                                   bool dynamic) {
    std::vector<Mesh*> meshes;
    meshes.reserve(parts_.size());
    for (auto& [material, builder] : parts_) {
        auto* geometry = new Geometry(builder->build());
        const std::string name = prefix + (material ? material->name : std::string("material"));
        const bool castShadow = material ? material->castShadow : true;
        auto* mesh = new Mesh(geometry, material, name, castShadow, true, dynamic);
        mesh->position = base;
        if (container) container->add(mesh);
        meshes.push_back(mesh);
    }
    parts_.clear();
    return meshes;
}

} // namespace game
