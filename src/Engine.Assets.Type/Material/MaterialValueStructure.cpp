#include "MaterialValueStructure.hpp"

import Engine.Serialization;
import Engine.Serialization.Structures;
import std;

using namespace hg::engine::graphics::material;
using namespace hg::engine::serialization;
using namespace hg;

namespace {
	/* Stored numbers: never reordered or reused, independent of the variant order. */
	enum class ValueTag : u8 {
		eBool = 0u,
		eUint = 1u,
		eFloat4 = 2u,
		eGuid = 3u
	};

	constexpr std::array valueTags { ValueTag::eBool, ValueTag::eUint, ValueTag::eFloat4, ValueTag::eGuid };
}

bool engine::assets::requireSlots(ref<const StructScopedSlot> record_, std::initializer_list<StringView> keys_) {

	for (const auto key : keys_) {
		/* An unfilled slot is present, yet every read of it fails without reporting. */
		if (not record_.hasRecordSlot(key) || not record_.getSlot<void>(key).asStruct().slot()->hasPayload()) {
			record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "material entry lacks a required key");
			return false;
		}
	}
	return true;
}

void engine::assets::serializeMaterialValue(ref<const MaterialValue> value_, mref<StructScopedSlot> record_) {

	std::visit(
		[&record_]<class Type_>(const Type_& stored_) {
			if constexpr (std::is_same_v<Type_, bool>) {
				record_.insertSlot<u8>("case") << static_cast<u8>(ValueTag::eBool);
				record_.insertSlot<bool>("value") << stored_;

			} else if constexpr (std::is_same_v<Type_, u32>) {
				record_.insertSlot<u8>("case") << static_cast<u8>(ValueTag::eUint);
				record_.insertSlot<u32>("value") << stored_;

			} else if constexpr (std::is_same_v<Type_, std::array<f32, 4>>) {
				record_.insertSlot<u8>("case") << static_cast<u8>(ValueTag::eFloat4);
				record_.insertSlot<f32>("x") << stored_[0];
				record_.insertSlot<f32>("y") << stored_[1];
				record_.insertSlot<f32>("z") << stored_[2];
				record_.insertSlot<f32>("w") << stored_[3];

			} else {
				static_assert(std::is_same_v<Type_, Guid>, "material value case without a stored form");
				record_.insertSlot<u8>("case") << static_cast<u8>(ValueTag::eGuid);
				insert_named_guid_slot(record_, "value", stored_);
			}
		},
		value_
	);
}

bool engine::assets::hydrateMaterialValue(
	ref<const StructScopedSlot> record_,
	ref<Asset> owner_,
	ref<MaterialValue> target_
) {

	auto tag = ValueTag {};
	if (not requireSlots(record_, { "case" })) {
		return false;
	}

	if (not readEnum<ValueTag>(record_.getSlot<u8>("case"), valueTags, tag)) {
		return false;
	}

	switch (tag) {
		case ValueTag::eBool: {
			if (not requireSlots(record_, { "value" })) {
				return false;
			}

			auto value = bool {};
			record_.getSlot<bool>("value") >> value;
			target_ = MaterialValue { value };
			break;
		}
		case ValueTag::eUint: {
			if (not requireSlots(record_, { "value" })) {
				return false;
			}

			auto value = u32 {};
			record_.getSlot<u32>("value") >> value;
			target_ = MaterialValue { value };
			break;
		}
		case ValueTag::eFloat4: {
			if (not requireSlots(record_, { "x", "y", "z", "w" })) {
				return false;
			}

			auto value = std::array<f32, 4> {};
			record_.getSlot<f32>("x") >> value[0];
			record_.getSlot<f32>("y") >> value[1];
			record_.getSlot<f32>("z") >> value[2];
			record_.getSlot<f32>("w") >> value[3];
			target_ = MaterialValue { value };
			break;
		}
		case ValueTag::eGuid: {
			if (not requireSlots(record_, { "value" })) {
				return false;
			}

			target_ = MaterialValue { get_named_guid_slot(record_, "value") };
			break;
		}
	}

	if (record_.reportUnreadKeys()) {
		owner_.markUnknownData();
	}

	return true;
}

void engine::assets::serializeNamedValues(
	ref<const Vector<MaterialNamedValue>> values_,
	ref<StructScopedSlot> record_,
	StringView key_
) {

	auto seq = record_.insertSlot<void>(key_).intoSeq();
	for (const auto& entry : values_) {
		auto slot = seq.addRecordSlot().intoStruct();
		slot.insertSlot<string>("label") << entry.label;
		serializeMaterialValue(entry.value, slot.insertStructSlot("value"));
	}
	seq.leaveSlot();
}

bool engine::assets::hydrateNamedValues(
	ref<const StructScopedSlot> record_,
	StringView key_,
	ref<Asset> owner_,
	ref<Vector<MaterialNamedValue>> target_
) {

	target_.clear();
	if (not record_.hasRecordSlot(key_)) {
		return true;
	}

	const auto seq = record_.getSlot<void>(key_).asSeq();
	const auto count = seq.getRecordCount();
	for (auto i = s64 {}; i < count; ++i) {

		auto slot = seq.getRecordSlot(i).asStruct();
		auto entry = MaterialNamedValue {};
		if (not requireSlots(slot, { "label", "value" })) {
			return false;
		}

		slot.getSlot<string>("label") >> entry.label;
		if (not hydrateMaterialValue(slot.getStructSlot("value"), owner_, entry.value)) {
			return false;
		}

		if (slot.reportUnreadKeys()) {
			owner_.markUnknownData();
		}

		target_.push_back(::hg::move(entry));
	}
	return true;
}
