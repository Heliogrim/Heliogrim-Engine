#pragma once

#include <cgltf.h>

import Engine.Common;
import std;

namespace hg::editor::import::gltf {
	/** The loaded bytes of each `cgltf_buffer`, in `cgltf_data::buffers` order; empty where a buffer has no data. */
	using BufferBytes = Vector<std::span<const _::byte>>;

	/**
	 * The one place that turns a buffer view into bytes, bounds-checked against the loaded buffer.
	 * Part B plugs the meshopt decode in here (a decoded view returns its own storage).
	 */
	[[nodiscard]] Result<std::span<const _::byte>, String> viewBytes(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ref<const cgltf_buffer_view> view_
	);

	/** Every component as `f32` (normalised integers mapped to [0,1] or [-1,1]); sparse substitution applied. */
	[[nodiscard]] Result<Vector<f32>, String> readFloats(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ref<const cgltf_accessor> accessor_
	);

	/** Scalar `u8`/`u16`/`u32` accessor as `u32`. */
	[[nodiscard]] Result<Vector<u32>, String> readIndices(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ref<const cgltf_accessor> accessor_
	);
}
