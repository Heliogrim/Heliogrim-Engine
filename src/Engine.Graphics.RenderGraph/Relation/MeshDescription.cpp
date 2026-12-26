#include "MeshDescription.hpp"

using namespace hg::engine::render::graph;
using namespace hg;

MeshDescription::MeshDescription() noexcept :
    InheritMeta() {}

MeshDescription::~MeshDescription() = default;

bool MeshDescription::isValueCompatible(const non_owning_rptr<const Description> other_) const noexcept {

    const auto& other = static_cast<cref<MeshDescription>>(*other_);

    // The layout is fixed to graphics::vertex, so all mesh descriptions are compatible.
    return true;
}

cref<MeshDescription::MeshDataLayout> MeshDescription::getMeshDataLayout() const noexcept {
    return _layout;
}
