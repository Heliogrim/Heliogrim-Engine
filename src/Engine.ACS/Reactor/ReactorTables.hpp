#pragma once

#include <span>

#include "ReactorDecl.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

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
		DenseMap<ptr<const void>, IdRange> watchers;
		/** Longest path of the flow graph without feedback edges, plus 1 [24]. */
		u16 microCycleBound = 1u;
		/** Only then can the runtime cap be hit [24]. */
		bool hasFeedback = false;
		/** No inbox, no wakeOn, no maxDt [25]; in registration order, for the editor. */
		Vector<ReactorId> neverWoken;
	};

	/** Offset from the slot base; ordinal counts entries of one tag. */
	struct ShapeEntry {
		ptr<const void> tag;
		u32 offset;
		u16 ordinal;
	};

	struct ShapeDesc {
		ptr<const void> shape;
		std::span<const ShapeEntry> entries;
	};
}
