#include "GraphicsMaterial.hpp"

import Engine.Serialization;

using namespace hg::engine::serialization;
using namespace hg::engine::assets;
using namespace hg;

template <>
void access::Structure<GraphicsMaterial>::serialize(cref<GraphicsMaterial> self_, mref<StructScopedSlot> record_) {

	// TODO: Serialize _prototype and _params; only the asset base is written.

	/**/

	Structure<Asset>::serialize(self_, ::hg::move(record_));
}

template <>
void access::Structure<GraphicsMaterial>::hydrate(cref<StructScopedSlot> record_, GraphicsMaterial& target_) {

	Structure<Asset>::hydrate(record_, target_);

	/**/

	// TODO: Hydrate _prototype and _params; only the asset base is read.
}