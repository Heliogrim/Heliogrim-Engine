#pragma once

#include "FreshGuids.hpp"
#include "../Actor/ActorGuid.hpp"
#include "../Component/ComponentGuid.hpp"
#include "../Handle/Handle.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Serialization;
import std;
#endif

namespace hg {
	class Actor;
}

namespace hg::engine::acs {
	inline constexpr u32 actorHolder = ~0u;

	// Holder of a component which has no serial yet; see `PendingRefs::rebindHolder`.
	inline constexpr u32 unboundHolder = ~0u - 1u;

	struct LayoutEntry {
		u32 entry;
		u64 layoutHash;
	};

	using ComponentLocator = std::variant<std::monostate, ComponentGuid, String, LayoutEntry>;

	struct RefTarget {
		ActorGuid actor;
		ComponentLocator component;
	};

	struct ResolvedTarget {
		Handle actor;
		ComponentKey component;
		type_id actual;
	};

	enum class BindResult : u8 {
		eBound,
		eSkipped,
		eMistyped
	};

	using bind_fn = BindResult (*)(ref<Actor> owner_, u32 holder_, u32 ordinal_, ref<const ResolvedTarget> target_);

	struct PendingRef {
		u32 owner;
		u32 holder;
		u32 ordinal;
		RefTarget target;
		bind_fn bind;
		StringView field;
		type_id expected;
	};

	class PendingRefs final {
	private:
		Vector<PendingRef> _entries;
		u32 _owner = 0u;

	public:
		void setOwner(const u32 staged_) noexcept;

		void push(u32 holder_, u32 ordinal_, mref<RefTarget> target_, bind_fn bind_, StringView field_, type_id expected_);

		void truncate(const size_t size_) noexcept;

		void rebindHolder(const size_t from_, const ComponentSerial serial_) noexcept;

		[[nodiscard]] u32 owner() const noexcept;

		[[nodiscard]] size_t size() const noexcept;

		[[nodiscard]] std::span<const PendingRef> entries() const noexcept;
	};

	enum class UnresolvedReason : u8 {
		eNoActor,
		eNoComponent,
		eMistyped
	};

	struct UnresolvedRef {
		PendingRef entry;
		UnresolvedReason reason;
		type_id actual;
	};

	/**
	 * `homed_` is indexed by `PendingRef::owner`; a null element drops the entries of that actor.
	 *
	 * With `fresh_`, an entry only reaches the actors of that table; its target keeps the stored guids for the report.
	 */
	[[nodiscard]] Vector<UnresolvedRef> resolvePending(
		std::span<const ptr<Actor>> homed_,
		std::span<const PendingRef> entries_,
		const nmpt<const FreshGuids> fresh_ = nullptr
	);

	// Warns once per entry and marks its owner as carrying unknown data.
	// `homed_` must be the span `resolvePending` got, as each entry indexes its owner in it.
	void reportUnresolved(
		std::span<const ptr<Actor>> homed_,
		std::span<const UnresolvedRef> unresolved_,
		ref<serialization::LoadContext> ctx_
	);
}
