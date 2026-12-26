#include "GraphicsMaterialPrototype.hpp"
#include "MaterialValueStructure.hpp"

import Engine.Serialization;
import Engine.Serialization.Structures;
import std;

using namespace hg::engine::serialization;
using namespace hg::engine::assets;
using namespace hg;

namespace {
	using hg::engine::graphics::material::MaterialInput;
	using hg::engine::graphics::material::MaterialInputKind;
	using hg::engine::graphics::material::MaterialInputType;

	constexpr std::array inputTypes {
		MaterialInputType::eBool,
		MaterialInputType::eFloat,
		MaterialInputType::eVec2,
		MaterialInputType::eVec3,
		MaterialInputType::eVec4,
		MaterialInputType::eUint,
		MaterialInputType::eTexture2D,
		MaterialInputType::eTexture2DArray,
		MaterialInputType::eTextureCube,
		MaterialInputType::eTexture3D
	};

	constexpr std::array inputKinds { MaterialInputKind::eStatic, MaterialInputKind::eInstance };

	/* False stops the load: an unknown type would reach the layout code. */
	[[nodiscard]] bool hydrateInput(ref<const StructScopedSlot> record_, ref<Asset> owner_, ref<MaterialInput> target_);
}

template <>
void access::Structure<GraphicsMaterialPrototype>::serialize(
	cref<GraphicsMaterialPrototype> self_,
	mref<StructScopedSlot> record_
) {

	record_.insertSlot<string>("module") << self_._module;

	auto inputs = record_.insertSlot<void>("inputs").intoSeq();
	for (const auto& input : self_._inputs) {
		auto slot = inputs.addRecordSlot().intoStruct();
		slot.insertSlot<string>("label") << input.label;
		slot.insertSlot<u8>("type") << static_cast<u8>(input.type);
		slot.insertSlot<u8>("kind") << static_cast<u8>(input.kind);
		slot.insertSlot<bool>("overridable") << input.overridable;
		serializeMaterialValue(input.fallback, slot.insertStructSlot("fallback"));
	}
	inputs.leaveSlot();

	auto staticSets = record_.insertSlot<void>("staticSets").intoSeq();
	for (const auto& set : self_._staticSets) {
		auto slot = staticSets.addRecordSlot().intoStruct();
		slot.insertSlot<string>("name") << set.name;
		serializeNamedValues(set.values, slot, "values");
	}
	staticSets.leaveSlot();

	/**/

	Structure<Asset>::serialize(self_, ::hg::move(record_));
}

template <>
void access::Structure<GraphicsMaterialPrototype>::hydrate(
	cref<StructScopedSlot> record_,
	GraphicsMaterialPrototype& target_
) {

	Structure<Asset>::hydrate(record_, target_);

	/**/

	record_.getSlot<string>("module") >> target_._module;

	target_._inputs.clear();
	if (record_.hasRecordSlot("inputs")) {
		const auto seq = record_.getSlot<void>("inputs").asSeq();
		const auto count = seq.getRecordCount();
		for (auto i = s64 {}; i < count; ++i) {
			auto slot = seq.getRecordSlot(i).asStruct();
			auto input = MaterialInput {};
			if (not hydrateInput(slot, target_, input)) {
				/* The first error stays; this one only guarantees there is one. */
				record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "material input did not load");
				return;
			}

			if (slot.reportUnreadKeys()) {
				target_.markUnknownData();
			}

			target_._inputs.push_back(::hg::move(input));
		}
	}

	target_._staticSets.clear();
	if (record_.hasRecordSlot("staticSets")) {
		const auto seq = record_.getSlot<void>("staticSets").asSeq();
		const auto count = seq.getRecordCount();
		for (auto i = s64 {}; i < count; ++i) {
			auto slot = seq.getRecordSlot(i).asStruct();
			auto set = MaterialStaticSet {};
			if (not requireSlots(slot, { "name", "values" })) {
				/* The first error stays; this one only guarantees there is one. */
				record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "material static set did not load");
				return;
			}

			slot.getSlot<string>("name") >> set.name;
			if (not hydrateNamedValues(slot, "values", target_, set.values)) {
				/* The first error stays; this one only guarantees there is one. */
				record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "material static set did not load");
				return;
			}

			if (slot.reportUnreadKeys()) {
				target_.markUnknownData();
			}

			target_._staticSets.push_back(::hg::move(set));
		}
	}
}

/**/

namespace {
	[[nodiscard]] bool hydrateInput(ref<const StructScopedSlot> record_, ref<Asset> owner_, ref<MaterialInput> target_) {

		if (not requireSlots(record_, { "label", "type", "kind", "overridable", "fallback" })) {
			return false;
		}

		record_.getSlot<string>("label") >> target_.label;
		if (not readEnum<MaterialInputType>(record_.getSlot<u8>("type"), inputTypes, target_.type)) {
			return false;
		}

		if (not readEnum<MaterialInputKind>(record_.getSlot<u8>("kind"), inputKinds, target_.kind)) {
			return false;
		}

		record_.getSlot<bool>("overridable") >> target_.overridable;
		return hydrateMaterialValue(record_.getStructSlot("fallback"), owner_, target_.fallback);
	}
}
