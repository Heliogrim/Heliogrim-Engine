#include "SceneShape.hpp"

using namespace hg::engine::render::graph;
using namespace hg;

Shape hg::engine::render::graph::makeSceneShape() {
	return Shape { "scene", { slot("depth"), slot("lighting"), slot("post"), slot("present") } };
}
