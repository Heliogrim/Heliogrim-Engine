#pragma once

#include <span>

#include "ReactorDecl.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg {
	class ActorClass;
}

namespace hg::engine::acs {
	struct IdRange {
		u32 begin = 0u;
		u32 count = 0u;
	};

	struct ReactorRow {
		/** Index into ReactorRegistry::decls(). */
		ReactorId id;
		/** Place in the linear order. */
		u16 position;
		/** Reactors of one level have no order between them and may run in parallel. */
		u16 level;
		/** Copied from the declaration: the runner reads tables only [25]. */
		u8 mounts;
		Opt<f32> maxDt;
		/** Into ReactorTables::emitList. */
		IdRange emits;
	};

	/** One parameter of a bound reactor on one shape. */
	struct ParamSlot {
		/** eComponent: the offset; eEach: index into ReactorTables::offsetList. */
		u32 firstOffset;
		/** eComponent: 1; eEach: the number of entries; eInbox and eSelf: 0. */
		u16 count;
	};

	struct ShapeBinding {
		ptr<const ::hg::ActorClass> shape;
		ReactorId reactor;
		/** Into ReactorTables::slotList, one ParamSlot per parameter. */
		IdRange slots;
	};

	struct ReactorTables {
		/** In linear order. */
		Vector<ReactorRow> rows;
		Vector<EmitDecl> emitList;
		/** Flat; consumers and watchers index into these. */
		Vector<ReactorId> consumerList;
		/** Message -> reactors taking Inbox<M>, in linear order. */
		DenseMap<MessageId, IdRange> consumers;
		Vector<ReactorId> watcherList;
		/** Component tag -> wakeOn reactors, in linear order. */
		DenseMap<ComponentTag, IdRange> watchers;
		/** Longest path of the flow graph without feedback edges, plus 1 [24]. */
		u16 microCycleBound = 1u;
		/** Only then can the runtime cap be hit [24]. */
		bool hasFeedback = false;
		/** No inbox, no wakeOn, no maxDt [25]; in registration order, for the editor. */
		Vector<ReactorId> neverWoken;
		/** Sorted (reactor position, shape order of the input). */
		Vector<ShapeBinding> bindings;
		Vector<ParamSlot> slotList;
		/** Each<T>: the offsets of every T of the shape, in ordinal order. */
		Vector<u32> offsetList;
		/** Shape -> its bindings, a range of shapeBindingList (indices into bindings). */
		DenseMap<ptr<const ::hg::ActorClass>, IdRange> shapeBindings;
		Vector<u32> shapeBindingList;
		/** Per row: the runtime flags the runner looks up [40], ranges into flagList. */
		Vector<IdRange> requireFlags, excludeFlags;
		Vector<FlagTag> flagList;
	};

	/** Offset from the slot base; ordinal counts entries of one tag. */
	struct ShapeEntry {
		ComponentTag tag;
		u32 offset;
		u16 ordinal;
	};

	/** Entries of one tag come in ordinal order (0, 1, ...); the build pass asserts it. */
	struct ShapeDesc {
		ptr<const ::hg::ActorClass> shape;
		std::span<const ShapeEntry> entries;
	};
}
