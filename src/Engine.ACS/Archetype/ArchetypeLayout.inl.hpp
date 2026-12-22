#pragma once

/**
 * Binary layout dump of archetype slots; included by `ArchetypeDefinition.inl.hpp`.
 *
 * Format: `LayoutHeader`, then per slot and entry the payload, then one `LayoutFixup` per ActorRef/ComponentRef field, then one
 * `ActorGuid` per slot.
 * Nothing in the stream depends on the in-memory layout (offsets, sizeof, stride), so it loads in every build config.
 *
 * Every slot type specializes `access::Layout<T>` with a constexpr `fields` array (HG_LAYOUT_RAW / HG_LAYOUT_MASK);
 * its copy plan streams the listed members only. Optional `assets` with `dumpAssets` / `resolveAsset` append asset
 * guids, resolved in a separate pass. The optional `refs` tuple of member pointers names the ActorRef and
 * ComponentRef fields. Saved data never holds runtime keys: the fixup carries the target guid and locator; refs load
 * empty and the unit's resolve pass binds them.
 */
#include <Engine.Serialization/Access/__fwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Asserts;
import Engine.Assets;
import Engine.Common;
import Engine.Serialization;
#endif

namespace hg::engine::acs {
	// Mixed into every layout hash; raise it when the stream format changes, so old dumps are rejected.
	inline constexpr u64 layoutFormatRevision = 1uLL;

	struct LayoutHeader {
		u64 hash;
		u64 count;
		// Stream bytes per slot (payloads only), not the in-memory stride.
		u64 slotSize;
	};

	struct LayoutFixup {
		u32 slot;
		// Ordinal of the ref field within its slot, in `visit_refs` order.
		u32 field;
		// Invalid for an empty ref.
		Guid actor;
		// 0 = actor, 1 = archetype entry (`entry`), 2 = pooled component (`component`).
		u32 kind;
		u32 entry;
		// Kind 1 keeps the target class's layout hash in the first 8 bytes.
		Guid component;
	};

	static_assert(sizeof(LayoutFixup) == 48uLL);

	inline constexpr u32 fixupActor = 0u;
	inline constexpr u32 fixupEntry = 1u;
	inline constexpr u32 fixupComponent = 2u;

	template <typename Type_> requires std::is_trivially_copyable_v<Type_>
	void put_bytes(ref<Vector<std::byte>> out_, ref<const Type_> value_) {
		const auto bytes = std::as_bytes(std::span<const Type_, 1uLL> { std::addressof(value_), 1uLL });
		out_.insert(out_.end(), bytes.begin(), bytes.end());
	}

	template <typename Type_> requires std::is_trivially_copyable_v<Type_>
	[[nodiscard]] bool take_bytes(ref<std::span<const std::byte>> in_, ref<Type_> value_) {
		if (in_.size() < sizeof(Type_)) {
			return false;
		}

		std::memcpy(std::addressof(value_), in_.data(), sizeof(Type_));
		in_ = in_.subspan(sizeof(Type_));
		return true;
	}

	/* Copy plan: `Layout<T>::fields` folded at compile time into constant-size runs and masked bytes. */

	struct CopyRun {
		u64 stream;
		u64 member;
		u64 size;
	};

	struct CheckedByte {
		u64 stream;
		u64 member;
		u8 mask;
	};

	template <typename Type_>
	struct copy_plan {
		static_assert(
			engine::serialization::access::layout_fields<Type_>,
			"Archetype slot types specialize access::Layout with a `fields` array."
		);

		using layout = engine::serialization::access::Layout<Type_>;
		using kind = engine::serialization::access::LayoutFieldKind;

		// {runs, checks, stream size}
		[[nodiscard]] static consteval std::array<u64, 3uLL> counts() noexcept {
			std::array<u64, 3uLL> result {};
			bool merge = false;
			u64 end = 0uLL;
			for (const auto& field : layout::fields) {
				if (field.kind == kind::eRaw) {
					result[0] += (merge && end == field.offset) ? 0uLL : 1uLL;
					end = field.offset + field.size;
					merge = true;

				} else {
					++result[1];
					merge = false;
				}

				result[2] += field.size;
			}
			return result;
		}

		inline constexpr static u64 stream_size = counts()[2];

		inline constexpr static auto runs = [] {
			std::array<CopyRun, counts()[0]> result {};
			u64 count = 0uLL;
			u64 stream = 0uLL;
			bool merge = false;
			for (const auto& field : layout::fields) {
				if (field.kind == kind::eRaw) {
					if (merge && result[count - 1uLL].member + result[count - 1uLL].size == field.offset) {
						result[count - 1uLL].size += field.size;

					} else {
						result[count++] = CopyRun { stream, field.offset, field.size };
					}

					merge = true;

				} else {
					merge = false;
				}
				stream += field.size;
			}
			return result;
		}();

		inline constexpr static auto checks = [] {
			std::array<CheckedByte, counts()[1]> result {};
			u64 count = 0uLL;
			u64 stream = 0uLL;
			for (const auto& field : layout::fields) {
				if (field.kind == kind::eMask) {
					result[count++] = CheckedByte { stream, field.offset, field.mask };
				}
				stream += field.size;
			}
			return result;
		}();
	};

	// Asset guids follow the copy plan payload; `Layout<T>::assets` of them.
	template <typename Type_>
	[[nodiscard]] consteval u64 asset_count() noexcept {
		if constexpr (requires { engine::serialization::access::Layout<Type_>::assets; }) {
			return engine::serialization::access::Layout<Type_>::assets;

		} else {
			return 0uLL;
		}
	}

	template <typename Info_>
	[[nodiscard]] consteval u64 archetype_asset_count() noexcept {
		return []<u32... Entries_>(std::integer_sequence<u32, Entries_...>) {
			return (asset_count<slot_type_t<Info_, Info_::slot_of(Entries_)>>() + ... + 0uLL);
		}(std::make_integer_sequence<u32, Info_::entry_count> {});
	}

	template <typename Type_>
	[[nodiscard]] consteval u64 payload_size() noexcept {
		return copy_plan<Type_>::stream_size + asset_count<Type_>() * sizeof(AssetGuid);
	}

	// FNV-1a over the field list (name, kind, size, mask), asset and ref counts: a field change changes the archetype
	// layout hash; a member moving in memory does not.
	template <typename Type_>
	[[nodiscard]] consteval u64 field_hash() noexcept {
		u64 hash = 14695981039346656037uLL;
		const auto mixByte = [&](const u64 byte_) {
			hash = (hash ^ (byte_ & 0xFFuLL)) * 1099511628211uLL;
		};
		const auto mix = [&](const u64 value_) {
			for (u64 shift = 0uLL; shift < 64uLL; shift += 8uLL) {
				mixByte(value_ >> shift);
			}
		};
		for (const auto& field : engine::serialization::access::Layout<Type_>::fields) {
			for (auto name = field.name; *name != '\0'; ++name) {
				mixByte(static_cast<u8>(*name));
			}
			mixByte(0uLL);
			mix(static_cast<u64>(field.kind));
			mix(field.size);
			mix(field.mask);
		}
		mix(asset_count<Type_>());
		mix(std::tuple_size_v<decltype(refs_of<Type_>())>);
		return hash;
	}

	template <typename Type_>
	void dump_payload(ref<const Type_> self_, ref<Vector<std::byte>> out_) {
		using plan = copy_plan<Type_>;
		const auto base = out_.size();
		out_.resize(base + plan::stream_size);

		const ptr<std::byte> dst = out_.data() + base;
		const auto src = reinterpret_cast<ptr<const std::byte>>(std::addressof(self_));
		for (const auto& run : plan::runs) {
			std::memcpy(dst + run.stream, src + run.member, run.size);
		}
		for (const auto& check : plan::checks) {
			dst[check.stream] = src[check.member] & static_cast<std::byte>(check.mask);
		}

		if constexpr (asset_count<Type_>() > 0uLL) {
			std::array<AssetGuid, asset_count<Type_>()> guids {};
			engine::serialization::access::Layout<Type_>::dumpAssets(self_, guids);
			for (const auto& guid : guids) {
				put_bytes(out_, guid);
			}
		}
	}

	// First offset into in_ whose checked byte holds bits outside its mask, else ~0; the payload starts at at_.
	template <typename Type_>
	[[nodiscard]] u64 check_payload(std::span<const std::byte> in_, const u64 at_) noexcept {
		// Optional value check beyond the masks; returns an offset into the payload.
		if constexpr (requires { engine::serialization::access::Layout<Type_>::check(in_); }) {
			const u64 bad = engine::serialization::access::Layout<Type_>::check(
				in_.subspan(static_cast<size_t>(at_), static_cast<size_t>(payload_size<Type_>()))
			);
			if (bad != ~0uLL) {
				return at_ + bad;
			}
		}

		for (const auto& check : copy_plan<Type_>::checks) {
			if ((in_[at_ + check.stream] & ~static_cast<std::byte>(check.mask)) != std::byte {}) {
				return at_ + check.stream;
			}
		}

		return ~0uLL;
	}

	// Input is pre-validated; writes the member bytes only, never views the input as Type_.
	template <typename Type_>
	void commit_payload(std::span<const std::byte> in_, const u64 at_, ref<Type_> target_) noexcept {
		using plan = copy_plan<Type_>;
		const auto dst = reinterpret_cast<ptr<std::byte>>(std::addressof(target_));
		const ptr<const std::byte> src = in_.data() + at_;
		for (const auto& run : plan::runs) {
			std::memcpy(dst + run.member, src + run.stream, run.size);
		}
		for (const auto& check : plan::checks) {
			dst[check.member] = (dst[check.member] & ~static_cast<std::byte>(check.mask)) | src[check.stream];
		}
	}

	template <typename Type_>
	void resolve_payload(
		std::span<const std::byte> in_,
		const u64 at_,
		ref<Type_> target_,
		ref<engine::serialization::LoadContext> ctx_
	) {
		if constexpr (asset_count<Type_>() == 0uLL) {
			return;

		} else {
			for (u64 index = 0uLL; index < asset_count<Type_>(); ++index) {
				const u64 offset = at_ + copy_plan<Type_>::stream_size + index * sizeof(AssetGuid);
				AssetGuid guid = invalid_asset_guid;
				std::memcpy(std::addressof(guid), in_.data() + offset, sizeof(AssetGuid));
				if (not engine::serialization::access::Layout<Type_>::resolveAsset(target_, index, guid)) {
					ctx_.warn(
						engine::serialization::ReadError {
							engine::serialization::ReadError::Kind::eUnresolvedReference,
							static_cast<s64>(offset),
							static_cast<s64>(sizeof(AssetGuid)),
							{}
						}
					);
				}
			}
		}
	}

	template <typename Info_, u32... Entries_>
	[[nodiscard]] consteval u64 slot_payload_size(std::integer_sequence<u32, Entries_...>) noexcept {
		return (payload_size<slot_type_t<Info_, Info_::slot_of(Entries_)>>() + ... + 0uLL);
	}

	template <typename Info_, u32 Entry_>
	inline constexpr size_t entry_ref_count =
		std::tuple_size_v<decltype(refs_of<slot_type_t<Info_, Info_::slot_of(Entry_)>>())>;

	template <typename Info_, u32... Entries_>
	[[nodiscard]] consteval u64 slot_ref_count(std::integer_sequence<u32, Entries_...>) noexcept {
		return (entry_ref_count<Info_, Entries_> + ... + 0uLL);
	}

	/* Entry that holds the ref with this slot-wide `visit_refs` ordinal, `~0u` when out of range. */
	template <typename Info_>
	[[nodiscard]] constexpr u32 entry_of_ref(const u32 ordinal_) noexcept {
		return [ordinal_]<u32... Entries_>(std::integer_sequence<u32, Entries_...>) {
			size_t end = 0uLL;
			u32 found = ~0u;
			((end += entry_ref_count<Info_, Entries_>, found = found == ~0u && ordinal_ < end ? Entries_ : found), ...);
			return found;
		}(std::make_integer_sequence<u32, Info_::entry_count> {});
	}

	/* Visits every entry of a slot in stream order as `fn_(component, payloadOffset)`; Byte_ carries the constness. */

	template <typename Info_, u32 Entry_, typename Byte_, typename Fn_>
	void visit_entry(const ptr<Byte_> slot_, ref<u64> at_, ref<Fn_> fn_) {
		using type = slot_type_t<Info_, Info_::slot_of(Entry_)>;
		using object = std::conditional_t<std::is_const_v<Byte_>, const type, type>;
		fn_(*std::launder(reinterpret_cast<ptr<object>>(slot_ + Info_::entries[Entry_].offset)), at_);
		at_ += payload_size<type>();
	}

	template <typename Info_, typename Byte_, typename Fn_>
	void visit_entries(const ptr<Byte_> slot_, ref<u64> at_, Fn_&& fn_) {
		[&]<u32... Entries_>(std::integer_sequence<u32, Entries_...>) {
			(visit_entry<Info_, Entries_>(slot_, at_, fn_), ...);
		}(std::make_integer_sequence<u32, Info_::entry_count> {});
	}

	/* Visits every ref field of a slot in table order as `fn_(field, ordinal)`; Byte_ carries the constness. */

	template <typename Info_, u32 Entry_, typename Byte_, typename Fn_>
	void visit_entry_refs(const ptr<Byte_> slot_, ref<u32> ordinal_, ref<Fn_> fn_) {
		using type = slot_type_t<Info_, Info_::slot_of(Entry_)>;
		using object = std::conditional_t<std::is_const_v<Byte_>, const type, type>;

		auto& self = *std::launder(reinterpret_cast<ptr<object>>(slot_ + Info_::entries[Entry_].offset));
		std::apply(
			[&](const auto... members_) {
				(fn_(self.*members_, ordinal_++), ...);
			},
			refs_of<type>()
		);
	}

	template <typename Info_, typename Byte_, typename Fn_>
	void visit_refs(const ptr<Byte_> slot_, Fn_&& fn_) {
		u32 ordinal = 0u;
		[&]<u32... Entries_>(std::integer_sequence<u32, Entries_...>) {
			(visit_entry_refs<Info_, Entries_>(slot_, ordinal, fn_), ...);
		}(std::make_integer_sequence<u32, Info_::entry_count> {});
	}

	/* A slot type's `StructureRefs` must name the members of its `Layout` refs in order; both count the same ordinals. */
	template <typename Type_>
	[[nodiscard]] constexpr bool structure_refs_match_layout() noexcept {
		constexpr auto declared = holder_refs_of<Type_>();
		constexpr auto count = std::tuple_size_v<decltype(declared)>;
		if constexpr (count != std::tuple_size_v<decltype(refs_of<Type_>())>) {
			return false;

		} else {
			return []<size_t... Idx_>(std::index_sequence<Idx_...>) {
				return ([] {
					constexpr auto member = std::get<Idx_>(holder_refs_of<Type_>()).member;
					constexpr auto other = std::get<Idx_>(refs_of<Type_>());
					if constexpr (std::same_as<decltype(member), decltype(other)>) {
						return member == other;

					} else {
						return false;
					}
				}() && ...);
			}(std::make_index_sequence<count> {});
		}
	}

	template <typename Info_, u32... Entries_>
	[[nodiscard]] consteval bool slot_structure_refs_match_layout(std::integer_sequence<u32, Entries_...>) noexcept {
		return (structure_refs_match_layout<slot_type_t<Info_, Info_::slot_of(Entries_)>>() && ... && true);
	}

	/* `bind_fn` of a slot ref; `ordinal_` is the slot-wide `visit_refs` ordinal. */
	template <typename Info_>
	[[nodiscard]] BindResult bind_slot_ref(ref<Actor> owner_, [[maybe_unused]] u32 holder_, u32 ordinal_, ref<const ResolvedTarget> target_) {
		auto result = BindResult::eSkipped;
		visit_refs<Info_>(
			reinterpret_cast<ptr<std::byte>>(&owner_) - Info_::actor_offset,
			[&](auto& field_, const u32 current_) {
				if (current_ == ordinal_) {
					result = bind_ref(field_, target_);
				}
			}
		);
		return result;
	}

	template <typename Info_>
	void dump_layout(
		const u64 hash_,
		const ptr<const std::byte> slots_,
		const u32 count_,
		const u32 stride_,
		ref<Vector<std::byte>> out_
	) {
		constexpr u64 slotPayload = slot_payload_size<Info_>(std::make_integer_sequence<u32, Info_::entry_count> {});
		put_bytes(out_, LayoutHeader { hash_, count_, slotPayload });
		for (u32 index = 0u; index < count_; ++index) {
			u64 at = 0uLL;
			visit_entries<Info_>(
				slots_ + static_cast<size_t>(index) * stride_,
				at,
				[&](const auto& self_, u64) {
					dump_payload(self_, out_);
				}
			);
		}

		for (u32 index = 0u; index < count_; ++index) {
			visit_refs<Info_>(
				slots_ + static_cast<size_t>(index) * stride_,
				[&]<ref_field Ref_>(ref<const Ref_> field_, const u32 ordinal_) {
					LayoutFixup fixup {
						index, ordinal_, invalid_actor_guid, fixupActor, 0u, invalid_component_guid
					};
					if (not is_empty_ref(field_)) {
						const auto target = field_.get();
						::hg::assertd(target.has_value());
						if (target.has_value()) {
							if constexpr (is_actor_ref_v<Ref_>) {
								fixup.actor = target.value().guid();

							} else {
								const auto& component = target.value();
								const ptr<const Actor> actor = component.getOwner();
								fixup.actor = actor->guid();

								const auto* const actorClass = actor->getArchetype();
								const auto serial = static_cast<u32>(component.serial());
								if (actorClass != nullptr && serial < actorClass->entries().size()) {
									const u64 targetHash = actorClass->layoutHash();
									fixup.kind = fixupEntry;
									fixup.entry = serial;
									std::memcpy(std::addressof(fixup.component), std::addressof(targetHash), sizeof(u64));

								} else {
									fixup.kind = fixupComponent;
									fixup.component = component.guid();
								}
							}
						}
					}
					put_bytes(out_, fixup);
				}
			);
		}

		for (u32 index = 0u; index < count_; ++index) {
			const auto* const slot = slots_ + static_cast<size_t>(index) * stride_;
			const ActorGuid guid = std::launder(reinterpret_cast<ptr<const Actor>>(slot + Info_::actor_offset))->guid();
			put_bytes(out_, guid);
		}
	}

	// Header and total size against the target; the slot payloads, fixups and slot guids follow the header.
	template <typename Info_>
	[[nodiscard]] bool layout_fits(const u64 hash_, const u32 count_, std::span<const std::byte> in_) noexcept {
		using entry_sequence = std::make_integer_sequence<u32, Info_::entry_count>;
		constexpr u64 slotPayload = slot_payload_size<Info_>(entry_sequence {});
		constexpr u64 slotSize =
			slotPayload + slot_ref_count<Info_>(entry_sequence {}) * sizeof(LayoutFixup) + sizeof(ActorGuid);

		LayoutHeader header {};
		if (not take_bytes(in_, header) || header.hash != hash_ || header.count != count_ || header.slotSize != slotPayload) {
			return false;
		}

		// Divides instead of multiplying, so a hostile count cannot overflow.
		return in_.size() % slotSize == 0uLL && in_.size() / slotSize == count_;
	}

	/**
	 * Validates header, total size, the fixup table, every checked byte and every slot guid before writing; an error
	 * leaves slots_ untouched. Asset guids are left to `resolve_layout`. The stream holds no offsets or keys, so there is
	 * nothing of those to check.
	 */
	template <typename Info_>
	[[nodiscard]] Result<void, LayoutError> validate_layout(
		const u64 hash_,
		const ptr<std::byte> slots_,
		const u32 count_,
		const u32 stride_,
		std::span<const std::byte> in_
	) {
		using entry_sequence = std::make_integer_sequence<u32, Info_::entry_count>;
		constexpr u64 slotPayload = slot_payload_size<Info_>(entry_sequence {});

		if (in_.size() < sizeof(LayoutHeader)) {
			return Unexpected<LayoutError> { LayoutError { LayoutError::Kind::eMismatch, 0uLL } };
		}

		/**/

		{
			LayoutHeader header {};
			std::memcpy(std::addressof(header), in_.data(), sizeof(LayoutHeader));
			if (header.hash != hash_ || header.count != count_ || header.slotSize != slotPayload) {
				return Unexpected<LayoutError> { LayoutError { LayoutError::Kind::eMismatch, 0uLL } };
			}
		}
		if (not layout_fits<Info_>(hash_, count_, in_)) {
			return Unexpected<LayoutError> { LayoutError { LayoutError::Kind::eMismatch, sizeof(LayoutHeader) } };
		}

		const u64 fixupBase = sizeof(LayoutHeader) + static_cast<u64>(count_) * slotPayload;
		u64 fixupAt = fixupBase;
		u64 bad = ~0uLL;
		for (u32 index = 0u; index < count_ && bad == ~0uLL; ++index) {
			visit_refs<Info_>(
				static_cast<ptr<const std::byte>>(slots_ + static_cast<size_t>(index) * stride_),
				[&]<ref_field Ref_>(ref<const Ref_>, const u32 ordinal_) {
					LayoutFixup fixup {};
					std::memcpy(std::addressof(fixup), in_.data() + fixupAt, sizeof(LayoutFixup));
					// A ComponentRef has the actor kind only when it is empty; an ActorRef has no other.
					const bool kindFits = is_actor_ref_v<Ref_> ?
						fixup.kind == fixupActor :
						fixup.kind <= fixupComponent &&
						(fixup.kind == fixupActor) == (ActorGuid { fixup.actor } == invalid_actor_guid);
					if (bad == ~0uLL && (fixup.slot != index || fixup.field != ordinal_ || not kindFits)) {
						bad = fixupAt;
					}
					fixupAt += sizeof(LayoutFixup);
				}
			);
		}
		if (bad != ~0uLL) {
			return Unexpected<LayoutError> { LayoutError { LayoutError::Kind::eMismatch, bad } };
		}

		u64 at = sizeof(LayoutHeader);
		for (u32 index = 0u; index < count_ && bad == ~0uLL; ++index) {
			visit_entries<Info_>(
				static_cast<ptr<const std::byte>>(slots_ + static_cast<size_t>(index) * stride_),
				at,
				[&](const auto& self_, const u64 payloadAt_) {
					if (bad == ~0uLL) {
						bad = check_payload<std::remove_cvref_t<decltype(self_)>>(in_, payloadAt_);
					}
				}
			);
		}
		if (bad != ~0uLL) {
			return Unexpected<LayoutError> { LayoutError { LayoutError::Kind::eInvalidValue, bad } };
		}

		const u64 guidBase = in_.size() - static_cast<u64>(count_) * sizeof(ActorGuid);
		for (u32 index = 0u; index < count_; ++index) {
			const u64 guidAt = guidBase + index * sizeof(ActorGuid);
			ActorGuid guid = invalid_actor_guid;
			std::memcpy(std::addressof(guid), in_.data() + guidAt, sizeof(ActorGuid));
			if (guid == invalid_actor_guid) {
				return Unexpected<LayoutError> { LayoutError { LayoutError::Kind::eInvalidValue, guidAt } };
			}
		}
		return {};
	}

	// Validates, then commits.
	template <typename Info_, typename Restore_>
	[[nodiscard]] Result<void, LayoutError> load_layout(
		const u64 hash_,
		const ptr<std::byte> slots_,
		const u32 count_,
		const u32 stride_,
		std::span<const std::byte> in_,
		Restore_&& restore_
	) {
		using entry_sequence = std::make_integer_sequence<u32, Info_::entry_count>;
		constexpr u64 slotPayload = slot_payload_size<Info_>(entry_sequence {});
		if (auto valid = validate_layout<Info_>(hash_, slots_, count_, stride_, in_); not valid.has_value()) {
			return valid;
		}
		const u64 fixupBase = sizeof(LayoutHeader) + static_cast<u64>(count_) * slotPayload;

		u64 at = sizeof(LayoutHeader);
		auto cursor = in_.subspan(static_cast<size_t>(fixupBase));
		for (u32 index = 0u; index < count_; ++index) {
			const ptr<std::byte> slot = slots_ + static_cast<size_t>(index) * stride_;
			visit_entries<Info_>(
				slot,
				at,
				[&](auto& self_, const u64 payloadAt_) {
					commit_payload(in_, payloadAt_, self_);
				}
			);

			visit_refs<Info_>(
				slot,
				[&]<ref_field Ref_>(ref<Ref_> field_, u32) {
					LayoutFixup fixup {};
					std::ignore = take_bytes(cursor, fixup);
					if constexpr (is_component_ref_v<std::remove_cvref_t<decltype(field_)>>) {
						RefAccess::key(field_) = {};
					} else {
						RefAccess::handle(field_) = {};
					}
					RefAccess::cached(field_) = nullptr;
					RefAccess::epoch(field_) = ~0uLL;
				}
			);
		}

		const auto* const guids = in_.data() + in_.size() - static_cast<size_t>(count_) * sizeof(ActorGuid);
		for (u32 index = 0u; index < count_; ++index) {
			ActorGuid guid = invalid_actor_guid;
			std::memcpy(std::addressof(guid), guids + index * sizeof(ActorGuid), sizeof(ActorGuid));
			restore_(slots_ + static_cast<size_t>(index) * stride_, guid);
		}
		return {};
	}

	// Precondition: `load_layout` returned success for the same slots and input.
	template <typename Info_>
	void resolve_layout(
		const ptr<std::byte> slots_,
		const u32 count_,
		const u32 stride_,
		std::span<const std::byte> in_,
		ref<engine::serialization::LoadContext> ctx_
	) {
		u64 at = sizeof(LayoutHeader);
		for (u32 index = 0u; index < count_; ++index) {
			visit_entries<Info_>(
				slots_ + static_cast<size_t>(index) * stride_,
				at,
				[&](auto& self_, const u64 payloadAt_) {
					resolve_payload(in_, payloadAt_, self_, ctx_);
				}
			);
		}

		using entry_sequence = std::make_integer_sequence<u32, Info_::entry_count>;
		if constexpr (slot_ref_count<Info_>(entry_sequence {}) != 0uLL) {
			const auto pending = ctx_.pendingRefs();
			if (pending == nullptr) {
				// Nothing will bind them, so a save would drop the refs.
				for (u32 index = 0u; index < count_; ++index) {
					const ptr<std::byte> slot = slots_ + static_cast<size_t>(index) * stride_;
					bool named = false;
					visit_refs<Info_>(
						slot,
						[&]<ref_field Ref_>(ref<Ref_>, u32) {
							LayoutFixup fixup {};
							std::memcpy(std::addressof(fixup), in_.data() + at, sizeof(LayoutFixup));
							at += sizeof(LayoutFixup);
							named = named || ActorGuid { fixup.actor } != invalid_actor_guid;
						}
					);
					if (named) {
						std::launder(reinterpret_cast<ptr<Actor>>(slot + Info_::actor_offset))->markUnknownData();
					}
				}
				return;
			}

			const u32 base = pending->owner();
			u64 fixupAt = at;
			for (u32 index = 0u; index < count_; ++index) {
				pending->setOwner(base + index);
				visit_refs<Info_>(
					slots_ + static_cast<size_t>(index) * stride_,
					[&]<ref_field Ref_>(ref<Ref_>, const u32 ordinal_) {
						LayoutFixup fixup {};
						std::memcpy(std::addressof(fixup), in_.data() + fixupAt, sizeof(LayoutFixup));
						fixupAt += sizeof(LayoutFixup);
						if (ActorGuid { fixup.actor } == invalid_actor_guid) {
							return;
						}

						RefTarget target { ActorGuid { fixup.actor }, {} };
						if (fixup.kind == fixupEntry) {
							u64 targetHash = 0uLL;
							std::memcpy(std::addressof(targetHash), std::addressof(fixup.component), sizeof(u64));
							target.component = LayoutEntry { fixup.entry, targetHash };

						} else if (fixup.kind == fixupComponent) {
							target.component = ComponentGuid { fixup.component };
						}

						pending->push(
							actorHolder,
							ordinal_,
							::hg::move(target),
							&bind_slot_ref<Info_>,
							{},
							typename ::hg::refl::query_type_id<typename ref_target<Ref_>::type>::result {}()
						);
					}
				);
			}
			pending->setOwner(base);
		}
	}
}
