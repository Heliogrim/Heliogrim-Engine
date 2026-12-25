#pragma once

#include "GeometryRecords.hpp"
#include "Vertex.hpp"
#include "../Command/RetireQueue.hpp"
#include "../Pool/TableMirror.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::graphics {
	/** Range of one section in the global index pool, in indices. */
	struct IndexRange {
		u32 firstIndex;
		u32 indexCount;
	};

	struct GeometryDesc {
		math::fvec4 localSphere;
		math::fvec3 localMin;
		math::fvec3 localMax;
		// In vertices of the global vertex pool.
		u32 vertexOffset;
		std::span<const IndexRange> sections;
	};

	/** Sizes of the global pools, in elements. */
	struct PoolLimits {
		u64 vertexCount;
		u64 indexCount;
	};

	/** Local space box of the vertices and a sphere (centre, radius) around the box centre. */
	struct GeometryBounds {
		math::fvec4 localSphere;
		math::fvec3 localMin;
		math::fvec3 localMax;
	};

	[[nodiscard]] GeometryBounds computeBounds(const std::span<const vertex> vertices_);

	/** CPU side of the device-wide geometry tables; `add`, `remove` and `setCullClass` are thread safe. */
	class GeometryTables final {
	public:
		using this_type = GeometryTables;

	private:
		struct State;

	public:
		explicit GeometryTables(Arc<RetireQueue> queue_);

		GeometryTables(ref<const this_type>) = delete;

		GeometryTables(mref<this_type>) = delete;

		~GeometryTables();

	public:
		ref<this_type> operator=(ref<const this_type>) = delete;

		ref<this_type> operator=(mref<this_type>) = delete;

	private:
		// Shared with the retire items, which may run after the tables are gone.
		sptr<State> _state;
		Arc<RetireQueue> _queue;

	public:
		/** `None` if a range leaves its pool; nothing changes then. */
		[[nodiscard]] Opt<GeometryId> add(ref<const GeometryDesc> desc_, ref<const PoolLimits> limits_);

		/** The id and its sections are reused once the frame that freed it has retired; the entry's bytes stay for frames in flight. */
		void remove(const GeometryId id_);

		/** False for a class above 255 or an id that is not live. */
		bool setCullClass(const GeometryId id_, const u32 cullClass_);

	public:
		[[nodiscard]] ref<TableMirror<GeometryEntry>> entries();

		[[nodiscard]] ref<TableMirror<GeometrySection>> sections();

		// Four u8 classes per word, id 0 in the lowest byte.
		[[nodiscard]] ref<TableMirror<u32>> cullClasses();

		[[nodiscard]] ref<TableMirror<MaterialSlot>> materialSlots();
	};
}
