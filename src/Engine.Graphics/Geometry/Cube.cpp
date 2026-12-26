#include "Cube.hpp"

#include <Engine.Common/__macro.hpp>

#include "PolygonMesh.hpp"
#include "../Memory/MemoryType.hpp"

import Engine.Graphics.Core;

using namespace hg::engine::graphics;
using namespace hg;

Cube::~Cube() {}

ptr<Mesh> Cube::convert() const {
	return nullptr;
}

ref<math::uivec2> Cube::segments() noexcept {
	return _segment;
}

ref<math::fvec2> Cube::scale() noexcept {
	return _scale;
}
