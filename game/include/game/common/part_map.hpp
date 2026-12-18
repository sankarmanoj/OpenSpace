// Long Ascent — merge procedural parts by material into one mesh per material.
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"
#include "pookoo/scene.hpp"

namespace game {

class PartMap {
public:
    pookoo::MeshBuilder& get(pookoo::Material* material);

    std::vector<pookoo::Mesh*> finish(pookoo::Node* container,
                                      const pookoo::Vec3& base = {0.0f, 0.0f, 0.0f},
                                      const std::string& prefix = "",
                                      bool dynamic = false);

    bool empty() const noexcept { return parts_.empty(); }

private:
    std::vector<std::pair<pookoo::Material*, std::unique_ptr<pookoo::MeshBuilder>>> parts_;
};

} // namespace game
