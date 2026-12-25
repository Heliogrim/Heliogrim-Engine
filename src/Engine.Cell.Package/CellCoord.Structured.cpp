module Engine.Cell.Package;

import Engine.Common;
import Engine.Serialization;
import Engine.Serialization.Structures;
import std;

using namespace ::hg::engine::cell;
using namespace ::hg::engine;
using namespace ::hg::engine::serialization;
using namespace ::hg;

// Members of declarations that stay attached to the global module.
extern "C++" {
	template <>
	void access::Structure<CellKey>::serialize(const CellKey& self_, mref<StructScopedSlot> record_) {
		record_.insertSlot<s32>("x") << self_.coord.x;
		record_.insertSlot<s32>("z") << self_.coord.z;
		record_.insertSlot<u32>("layer") << static_cast<u32>(self_.layer);
	}

	template <>
	void access::Structure<CellKey>::hydrate(ref<const StructScopedSlot> record_, CellKey& target_) {
		auto layer = 0u;
		record_.getSlot<s32>("x") >> target_.coord.x;
		record_.getSlot<s32>("z") >> target_.coord.z;
		record_.getSlot<u32>("layer") >> layer;
		if (layer >= maxLayers) {
			record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "cell key layer is out of range");
			return;
		}

		target_.layer = static_cast<LayerId>(layer);
	}
}
