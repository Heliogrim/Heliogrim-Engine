#pragma once

#include <cgltf.h>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::import::gltf {
	/** The loaded bytes of each `cgltf_buffer`, in `cgltf_data::buffers` order; empty where a buffer has no data. */
	using BufferBytes = Vector<std::span<const _::byte>>;

	/** Bytes one translate may allocate for data sized from the file (accessors, meshopt views, strip expansion, images). */
	inline constexpr auto allocationBudgetBytes = u64 { 1 } << 30;

	/** The running allocation total of one translate; pass it by reference down the call chain. */
	struct AllocationBudget {
		u64 remaining = allocationBudgetBytes;
		bool exceeded = false;

		/** Takes `bytes_` from the budget; false (and `exceeded`) when it does not fit, before the caller allocates. */
		[[nodiscard]] bool charge(const u64 bytes_);
	};

	/**
	 * The one place that turns a buffer view into bytes, bounds-checked against the loaded buffer.
	 * A meshopt view returns its decoded bytes from `buffers_` (see `decodeMeshoptViews`).
	 */
	[[nodiscard]] Result<std::span<const _::byte>, String> viewBytes(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ref<const cgltf_buffer_view> view_
	);

	/** Whether the view is meshopt compressed (EXT or KHR). */
	[[nodiscard]] bool isMeshoptView(ref<const cgltf_buffer_view> view_);

	/** Whether the buffer is marked `"fallback": true` by a meshopt extension, so it carries no real bytes. */
	[[nodiscard]] bool isMeshoptFallback(ref<const cgltf_buffer> buffer_);

	/**
	 * Decodes every meshopt (`EXT_`/`KHR_meshopt_compression`) view once into `storage_`, which must outlive all reads,
	 * and grows `buffers_` by one slot per buffer view (at `buffers_count + view index`) that `viewBytes` returns.
	 * Sizes are checked against `byteStride * count`, the view length and the import cap before allocating. Empty on success.
	 */
	[[nodiscard]] String decodeMeshoptViews(
		ref<const cgltf_data> data_,
		ref<BufferBytes> buffers_,
		ref<Vector<Vector<_::byte>>> storage_,
		ref<AllocationBudget> budget_
	);

	/** Every component as `f32` (normalised integers mapped to [0,1] or [-1,1]); sparse substitution applied. */
	[[nodiscard]] Result<Vector<f32>, String> readFloats(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ref<const cgltf_accessor> accessor_,
		ref<AllocationBudget> budget_
	);

	/** Scalar `u8`/`u16`/`u32` accessor as `u32`. */
	[[nodiscard]] Result<Vector<u32>, String> readIndices(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ref<const cgltf_accessor> accessor_,
		ref<AllocationBudget> budget_
	);
}
