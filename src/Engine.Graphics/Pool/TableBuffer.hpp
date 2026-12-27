#pragma once

#include "TableGrowth.hpp"
#include "TableShape.hpp"
#include "TableUpload.hpp"
#include "../Buffer/Buffer.hpp"
#include "../Command/RetireQueue.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::graphics {
	class Device;

	/** `current_` if it holds `required_`, else at least `factor_` times it, rounded up to `step_` and clamped to `maximum_`. */
	[[nodiscard]] u64 grownCapacity(const u64 current_, const u64 required_, const f32 factor_, const u64 step_, const u64 maximum_);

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
