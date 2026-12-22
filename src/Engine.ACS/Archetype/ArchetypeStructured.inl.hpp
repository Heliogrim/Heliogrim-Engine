#pragma once

/**
 * Structured (record) serialization of archetype slots; included by `ArchetypeDefinition.inl.hpp`.
 *
 * Every slot type needs `access::Structure<T>`; records are keyed by entry path, e.g. "body/wheels/2/hub".
 */

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Serialization;
#endif

namespace hg::engine::acs {
	template <typename Info_>
	[[nodiscard]] constexpr bool slot_is_array(const u32 slot_) noexcept {
		for (u32 entry = 0u; entry < Info_::entry_count; ++entry) {
			if (Info_::slot_of(entry) == slot_ && Info_::entries[entry].arrayIndex != 0u) {
				return true;
			}
		}
		return false;
	}

	// Parent key, then the slot's own name, then the element index for array slots.
	template <typename Info_>
	void append_entry_key(ref<String> key_, const u32 entry_) {
		ref<const engine::acs::SlotEntry> entry = Info_::entries[entry_];
		if (entry.parentIndex != ~0u) {
			append_entry_key<Info_>(key_, entry.parentIndex);
			key_ += '/';
		}

		const auto path = Info_::slot_path(Info_::slot_of(entry_));
		key_ += path.substr(path.rfind('/') + 1uLL);

		if (slot_is_array<Info_>(Info_::slot_of(entry_))) {
			key_ += '/';
			key_ += std::to_string(entry.arrayIndex);
		}
	}

	template <typename Info_>
	[[nodiscard]] String entry_key(const u32 entry_) {
		String key {};
		append_entry_key<Info_>(key, entry_);
		return key;
	}

	template <typename Info_, u32 Entry_>
	void serialize_entry(const ptr<const std::byte> slot_, ref<engine::serialization::StructScopedSlot> components_) {
		using type = slot_type_t<Info_, Info_::slot_of(Entry_)>;
		const auto key = entry_key<Info_>(Entry_);

		const auto& component = *std::launder(reinterpret_cast<ptr<const type>>(slot_ + Info_::entries[Entry_].offset));
		auto record = components_.insertRecordSlot(key).intoStruct();
		if constexpr (needs_resolve_v<type>) {
			write_structured_refs<type>(component, record);
		}
		engine::serialization::access::Structure<type>::serialize(component, ::hg::move(record));
	}

	/* False when the entry's record is missing or was refused by migration; the entry keeps its constructed defaults. */
	template <typename Info_, u32 Entry_>
	[[nodiscard]] bool hydrate_entry(const ptr<std::byte> slot_, ref<const engine::serialization::StructScopedSlot> components_) {
		using type = slot_type_t<Info_, Info_::slot_of(Entry_)>;
		const auto key = entry_key<Info_>(Entry_);
		// Archives are untrusted input; a missing entry leaves the constructed defaults in place.
		if (not components_.hasRecordSlot(key)) {
			components_.warn(engine::serialization::ReadError::Kind::eMissingField, "archetype entry `" + key + "` is missing");
			return false;
		}

		// The slot type is authoritative for archetype entries, so a stored `@type` is not consulted.
		const auto migrated = migrateArchetypeRecord(type::typeId, components_.getRecordSlot(key).asStruct());
		if (not migrated.has_value()) {
			return false;
		}

		engine::serialization::access::Structure<type>::hydrate(
			migrated->slot(),
			*std::launder(reinterpret_cast<ptr<type>>(slot_ + Info_::entries[Entry_].offset))
		);

		using access_type = engine::serialization::access::Structure<type>;
		if constexpr (structure_ref_count<access_type, type>() != 0uLL) {
			push_refs<access_type, type>(
				migrated->slot(),
				*std::launder(reinterpret_cast<ptr<Actor>>(slot_ + Info_::actor_offset)),
				actorHolder,
				static_cast<u32>(slot_ref_count<Info_>(std::make_integer_sequence<u32, Entry_> {})),
				&bind_slot_ref<Info_>
			);
		}
		return true;
	}

	/* `<entry key> / <member>` of the first ref of any entry whose target is gone. */
	template <typename Info_>
	[[nodiscard]] Opt<String> find_dangling_slot_ref(ref<const Actor> actor_) {
		const auto slot = reinterpret_cast<ptr<const std::byte>>(&actor_) - Info_::actor_offset;

		Opt<String> found = None;
		[&]<u32... Entries_>(std::integer_sequence<u32, Entries_...>) {
			([&] {
				using type = slot_type_t<Info_, Info_::slot_of(Entries_)>;
				if (not found.has_value()) {
					const auto name = find_dangling_ref<type>(
						*std::launder(reinterpret_cast<ptr<const type>>(slot + Info_::entries[Entries_].offset))
					);
					if (name.has_value()) {
						found = Some(entry_key<Info_>(Entries_) + " / " + name.value());
					}
				}
			}(), ...);
		}(std::make_integer_sequence<u32, Info_::entry_count> {});
		return found;
	}
}
