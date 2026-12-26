#include "Plane.hpp"

#include <Engine.Common/__macro.hpp>

#include "PolygonMesh.hpp"
#include "Vertex.hpp"
#include "../Memory/MemoryType.hpp"

import Engine.Graphics.Core;

using namespace hg::engine::graphics;
using namespace hg;

Plane::Plane() :
	_grid({ 1 }),
	_scale({ 1.F }) {}

Plane::~Plane() = default;

ptr<Mesh> Plane::convert() const {
	return nullptr;
}

ref<math::uivec2> Plane::grid() noexcept {
	return _grid;
}

ref<math::fvec2> Plane::scale() noexcept {
	return _scale;
}
