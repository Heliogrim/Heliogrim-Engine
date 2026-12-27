#pragma once

#include "GeometryRecords.hpp"
#include "Vertex.hpp"
#include "../Command/RetireQueue.hpp"
#include "../Pool/TableBuffer.hpp"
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

	enum class DeviceTable : u32 {
		eEntries,
		eSections,
		eCullClasses,
		eMaterialSlots
	};

	constexpr auto deviceTableCount = 4u;

	/**
	 * The device-wide geometry tables; `add`, `remove` and `setCullClass` are thread safe,
	 * `takeUploads`, `accept` and `requeue` belong to the frame.
	 */
	class GeometryTables final {
	public:
		using this_type = GeometryTables;

	private:
		struct State;

	public:
		/** Without a device the uploads track sizes and bytes but hold no buffers. */
		explicit GeometryTables(Arc<RetireQueue> queue_, sptr<Device> device_ = {});

		GeometryTables(ref<const this_type>) = delete;

		GeometryTables(mref<this_type>) = delete;

		~GeometryTables();

	public:
		ref<this_type> operator=(ref<const this_type>) = delete;

		ref<this_type> operator=(mref<this_type>) = delete;

	private:
		// Shared with the retire items, which may run after the tables are gone.
		sptr<State> _state;

		// Not in State: the last retire item must not destroy buffers.
		sptr<Device> _device;
		Arc<RetireQueue> _queue;
		std::array<TableBuffer, deviceTableCount> _buffers;
		u32 _cullClassTakes = 0u;
		bool _taken = false;

	public:
		/** `None` if a range leaves its pool; nothing changes then. */
		[[nodiscard]] Opt<GeometryId> add(ref<const GeometryDesc> desc_, ref<const PoolLimits> limits_);

		/** The id and its sections are reused once the frame that freed it has retired; the entry's bytes stay for frames in flight. */
		void remove(const GeometryId id_);

		/** False for a class above 255 or an id that is not live. */
		bool setCullClass(const GeometryId id_, const u32 cullClass_);

		/**
		 * Drains the dirty runs, indexed by `DeviceTable`. Answer each take with one `accept` or `requeue`.
		 * Take the scene tables first, so no uploaded instance names an entry that is not uploaded.
		 */
		[[nodiscard]] TableUploads takeUploads();

		[[nodiscard]] TableUploads takeUploads(TableAllocate allocate_);

		/** Holds a taken batch back: its changes stay for the next take. Still answer it. */
		void withhold(ref<TableUploads> uploads_);

		void accept(mref<TableUploads> uploads_);

		/** The frame was dropped: the next take repeats the copy, the fill and the regions. */
		void requeue(mref<TableUploads> uploads_);

		/** Takes that carried cull classes so far; the scenes of the device compare it to refresh their block bounds. */
		[[nodiscard]] u32 cullClassTakes() const noexcept;

	public:
		[[nodiscard]] ref<TableMirror<GeometryEntry>> entries();

		[[nodiscard]] ref<TableMirror<GeometrySection>> sections();

		// Four u8 classes per word, id 0 in the lowest byte.
		[[nodiscard]] ref<TableMirror<u32>> cullClasses();

		[[nodiscard]] ref<TableMirror<MaterialSlot>> materialSlots();
	};
}
