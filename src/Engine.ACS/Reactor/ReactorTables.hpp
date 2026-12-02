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
