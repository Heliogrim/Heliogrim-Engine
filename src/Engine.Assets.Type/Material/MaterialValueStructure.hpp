#pragma once

#include <Engine.Serialization/Access/__fwd.hpp>

#include "../Asset.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.Types;
#endif

/* Stored form of material values, shared by the structures of both material assets. */
namespace hg::engine::assets {
	/* Keys of a nested entry are all required; a missing or unfilled one fails the load, so no made-up value gets saved back. */
	[[nodiscard]] bool requireSlots(
		ref<const serialization::StructScopedSlot> record_,
		std::initializer_list<StringView> keys_
	);

	void serializeMaterialValue(
		ref<const graphics::material::MaterialValue> value_,
		mref<serialization::StructScopedSlot> record_
	);

	/* False stops the load; the failure is reported on the slot. */
	[[nodiscard]] bool hydrateMaterialValue(
		ref<const serialization::StructScopedSlot> record_,
		ref<Asset> owner_,
		ref<graphics::material::MaterialValue> target_
	);

	void serializeNamedValues(
		ref<const Vector<graphics::material::MaterialNamedValue>> values_,
		ref<serialization::StructScopedSlot> record_,
		StringView key_
	);

	[[nodiscard]] bool hydrateNamedValues(
		ref<const serialization::StructScopedSlot> record_,
		StringView key_,
		ref<Asset> owner_,
		ref<Vector<graphics::material::MaterialNamedValue>> target_
	);
}
