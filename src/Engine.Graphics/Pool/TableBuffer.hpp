#pragma once

#include "TableMirror.hpp"
#include "../Buffer/Buffer.hpp"
#include "../Buffer/BufferRegion.hpp"
#include "../Command/RetireQueue.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::graphics {
	class Device;

	/** `current_` if it holds `required_`, else at least `factor_` times it, rounded up to `step_` and clamped to `maximum_`. */
	[[nodiscard]] u64 grownCapacity(const u64 current_, const u64 required_, const f32 factor_, const u64 step_, const u64 maximum_);

	/** No Vulkan calls. A requeued frame needs no call: the next upload repeats copy and fill. */
	struct TableGrowth {
		u64 size = 0uLL;
		u64 generation = 0uLL;
		// Bytes of the last buffer with uploaded content, while its copy is pending.
		u64 sourceSize = 0uLL;
		bool pending = false;

		/** True if the buffer in place stays as copy source; else the caller retires it, a submitted frame may use it. */
		bool grow(const u64 size_);

		/** True if the copy source retires now. */
		bool accept();

		[[nodiscard]] u64 copySize() const;

		/** Zeroes [copySize(), copySize() + fillSize()), so unwritten records match the mirrors. */
		[[nodiscard]] u64 fillSize() const;
	};

	/** One frame's work on one table; a pass records copy and fill, a later one the regions. */
	struct TableUpload {
		VkBuffer buffer = nullptr;
		u64 size = 0uLL;
		u64 generation = 0uLL;

		// Copied to offset 0 of `buffer`; null without growth of uploaded content.
		VkBuffer source = nullptr;
		u64 copySize = 0uLL;
		u64 fillSize = 0uLL;

		Vector<BufferRegion> regions;
		Vector<_::byte> bytes;
		/** The take held this batch back: no regions, the changes stay for the next one. */
		bool skipped = false;
	};

	using TableUploads = Vector<TableUpload>;

	template <typename Record_>
	void takeRunsInto(ref<TableUpload> upload_, ref<TableMirror<Record_>> mirror_) {
		auto runs = mirror_.takeRuns();
		upload_.regions = std::move(runs.regions);
		upload_.bytes = std::move(runs.bytes);
	}

	template <typename Record_>
	void requeueRuns(ref<TableMirror<Record_>> mirror_, ref<const TableUpload> upload_) {
		mirror_.requeueRegions(upload_.regions);
	}

	/** Capacities in records. */
	struct TableShape {
		StringView name;
		u64 stride;
		u64 initial = 1uLL;
		u64 maximum = std::numeric_limits<u64>::max();
		u64 step = 1uLL;
		f32 factor = 1.5F;
	};

	/** Returns a bound buffer of `size_` bytes, or `None`. */
	using TableAllocate = FnRef<Opt<Buffer>(u64 size_, ref<const TableShape> shape_)>;

	/** The device allocation; without a device the buffer is empty. */
	[[nodiscard]] Opt<Buffer> allocateTableBuffer(
		ref<const sptr<Device>> device_,
		const u64 size_,
		ref<const TableShape> shape_
	);

	/**
	 * One device buffer that grows by copy.
	 * `reserve`, `accept` and `describe` belong to the frame; `generation` is safe from any thread.
	 */
	class TableBuffer final {
	public:
		using this_type = TableBuffer;

	public:
		TableBuffer() = default;

		TableBuffer(ref<const this_type>) = delete;

		TableBuffer(mref<this_type>) = delete;

		/** Destroys at once: the owner dies only when no frame uses its buffers. */
		~TableBuffer();

	public:
		ref<this_type> operator=(ref<const this_type>) = delete;

		ref<this_type> operator=(mref<this_type>) = delete;

	private:
		// Held only to read or swap the members below; the frame is their one writer.
		mutable concurrent::SpinMutex _lock {};
		TableGrowth _growth;
		Buffer _buffer;
		Buffer _source;
		// Frame only, the largest failed size since the last growth; only a larger one logs.
		u64 _failedSize = 0uLL;

	public:
		/** False when the growth could not allocate, the buffer in place stays. Panics without a buffer in place. */
		[[nodiscard]] bool reserve(
			ref<RetireQueue> queue_,
			ref<const sptr<Device>> device_,
			const u64 required_,
			ref<const TableShape> shape_
		);

		[[nodiscard]] bool reserve(
			ref<RetireQueue> queue_,
			const u64 required_,
			ref<const TableShape> shape_,
			TableAllocate allocate_
		);

		void accept(ref<RetireQueue> queue_);

		void describe(ref<TableUpload> upload_) const;

		[[nodiscard]] u64 generation() const;
	};
}
