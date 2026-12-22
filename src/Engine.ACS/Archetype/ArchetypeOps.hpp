#pragma once

#include "LayoutError.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	class Registry;
}

namespace hg::engine::serialization {
	class StructScopedSlot;
	class LoadContext;
}

namespace hg::engine::acs {
	/**
	 * Input to `ArchetypeOps::construct`; every actor of the span gets a new actor guid and component guids.
	 */
	struct ArchetypeInit {
		ref<engine::acs::Registry> registry;
	};

	/**
	 * Type-erased operations over a span of archetype slots `(slots, count, stride)`.
	 *
	 * One indirect call per span, never per actor. Slots start at the slot base, the actor sits at
	 * `ClusterDesc::actorOffset` within each slot.
	 */
	struct ArchetypeOps {
		// Components in entry order (parents before children), then the actor.
		void (*construct)(ptr<std::byte> slots_, u32 count_, u32 stride_, cref<ArchetypeInit> init_);

		// Actor first, then components in reverse entry order.
		void (*destroy)(ptr<std::byte> slots_, u32 count_, u32 stride_);

		// Moves live slots to uninitialised memory and re-stamps owner and parent links; `src_` is left dead.
		void (*relocate)(ptr<std::byte> src_, ptr<std::byte> dst_, u32 count_, u32 stride_);

		// nullptr unless the archetype itself declares `tick`.
		void (*tick)(ptr<std::byte> slots_, u32 count_, u32 stride_);

		// Writes the component records of one slot under `Symbols::Components` of the actor record, keyed by entry
		// path ("body/wheels/2/hub").
		void (*serialize)(ptr<const std::byte> slot_, ref<engine::serialization::StructScopedSlot> record_);

		// Reads the component records written by `serialize` into a constructed slot.
		void (*hydrate)(ptr<std::byte> slot_, ref<const engine::serialization::StructScopedSlot> record_);

		// Appends header {layoutHash, count, stride}, then per slot each component's `access::Layout<T>` copy plan payload.
		void (*dumpLayout)(ptr<const std::byte> slots_, u32 count_, u32 stride_, ref<Vector<std::byte>> out_);

		/* Loads a dump into slots that are constructed and not homed yet, whose slot guids are unique within the dump (equal
		 * guids pass validation and fail only at homing). Validates everything first: an error leaves the slots untouched. */
		Result<void, LayoutError> (*loadLayout)(ptr<std::byte> slots_, u32 count_, u32 stride_, std::span<const std::byte> in_);

		/* Resolves the asset guids of a dump, unresolved ones warn and stay empty, and pushes its pending refs. Null only
		 * for an archetype with neither asset refs nor refs; call only after `loadLayout` returned success. */
		void (*resolveLayout)(
			ptr<std::byte> slots_,
			u32 count_,
			u32 stride_,
			std::span<const std::byte> in_,
			ref<engine::serialization::LoadContext> ctx_
		);

		// Index of the entry with this path key, `~0u` when the archetype has none.
		u32 (*findEntry)(StringView key_);

		/* Key of the entry holding the ref with this `visit_refs` ordinal, empty when unknown; null without refs. */
		String (*refEntryKey)(u32 ordinal_);

		// Path key of an entry; the inverse of `findEntry`.
		String (*entryKey)(u32 entry_);

		// `nullptr` without refs; else the name of the first ref in the slot whose target is gone.
		Opt<String> (*findDanglingRef)(ref<const Actor> actor_);
	};
}
