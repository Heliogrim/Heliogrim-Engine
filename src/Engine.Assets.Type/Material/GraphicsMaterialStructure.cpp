#include "GraphicsMaterial.hpp"
#include "MaterialValueStructure.hpp"

import Engine.Serialization;
import Engine.Serialization.Structures;
import std;

using namespace hg::engine::serialization;
using namespace hg::engine::assets;
using namespace hg;

template <>
void access::Structure<GraphicsMaterial>::serialize(cref<GraphicsMaterial> self_, mref<StructScopedSlot> record_) {

	insert_named_guid_slot(record_, "prototype", self_._prototype);
	insert_named_guid_slot(record_, "parent", self_._parent);
	record_.insertSlot<string>("staticSet") << self_._staticSet;
	serializeNamedValues(self_._overrides, record_, "overrides");

	/**/

	Structure<Asset>::serialize(self_, ::hg::move(record_));
}

template <>
void access::Structure<GraphicsMaterial>::hydrate(cref<StructScopedSlot> record_, GraphicsMaterial& target_) {

	Structure<Asset>::hydrate(record_, target_);

	/**/

	if (record_.hasRecordSlot("prototype")) {
		target_._prototype = get_named_guid_slot<AssetGuid>(record_, "prototype");
	}
	if (record_.hasRecordSlot("parent")) {
		target_._parent = get_named_guid_slot<AssetGuid>(record_, "parent");
	}
	record_.getSlot<string>("staticSet") >> target_._staticSet;
	if (not hydrateNamedValues(record_, "overrides", target_, target_._overrides)) {
		/* The first error stays; this one only guarantees there is one. */
		record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "material overrides did not load");
	}
}