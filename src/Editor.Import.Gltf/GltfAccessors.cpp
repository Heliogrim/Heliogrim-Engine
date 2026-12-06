#include "GltfAccessors.hpp"

import Engine.Common;
import std;

using namespace hg::editor::import;
using namespace hg::editor::import::gltf;
using namespace hg;

namespace {
	using Bytes = std::span<const _::byte>;

	Unexpected<String> fail(String message_) {
		return Unexpected<String> { std::move(message_) };
	}

	u64 componentSize(const cgltf_component_type type_) {
		switch (type_) {
			case cgltf_component_type_r_8:
			case cgltf_component_type_r_8u: return 1;
			case cgltf_component_type_r_16:
			case cgltf_component_type_r_16u: return 2;
			case cgltf_component_type_r_32u:
			case cgltf_component_type_r_32f: return 4;
			default: return 0;
		}
	}

	template <typename Value_>
	Value_ load(const _::byte* at_) {
		auto value = Value_ {};
		std::memcpy(&value, at_, sizeof(Value_));
		return value;
	}

	f32 toFloat(const _::byte* at_, const cgltf_component_type type_, const bool normalised_) {
		switch (type_) {
			case cgltf_component_type_r_8: {
				const auto v = static_cast<f32>(load<s8>(at_));
				return normalised_ ? std::max(v / 127.F, -1.F) : v;
			}
			case cgltf_component_type_r_8u: {
				const auto v = static_cast<f32>(load<u8>(at_));
				return normalised_ ? v / 255.F : v;
			}
			case cgltf_component_type_r_16: {
				const auto v = static_cast<f32>(load<s16>(at_));
				return normalised_ ? std::max(v / 32767.F, -1.F) : v;
			}
			case cgltf_component_type_r_16u: {
				const auto v = static_cast<f32>(load<u16>(at_));
				return normalised_ ? v / 65535.F : v;
			}
			case cgltf_component_type_r_32u: return static_cast<f32>(load<u32>(at_));
			default: return load<f32>(at_);
		}
	}

	u32 toIndex(const _::byte* at_, const cgltf_component_type type_) {
		switch (type_) {
			case cgltf_component_type_r_8u: return load<u8>(at_);
			case cgltf_component_type_r_16u: return load<u16>(at_);
			default: return load<u32>(at_);
		}
	}

	/** `count_` elements of `elementSize_` at `stride_` (0: tight) from `offset_` must lie inside `whole_`. */
	String checkRange(const Bytes whole_, const u64 offset_, const u64 count_, const u64 stride_, const u64 elementSize_) {
		if (count_ == 0) {
			return {};
		}
		if (stride_ != 0 and stride_ < elementSize_) {
			return "stride is smaller than the element";
		}
		if (offset_ > whole_.size() or elementSize_ > whole_.size() - offset_) {
			return "accessor starts past the buffer view";
		}
		const auto room = whole_.size() - offset_ - elementSize_;
		if ((count_ - 1) > room / (stride_ == 0 ? elementSize_ : stride_)) {
			return "accessor runs past the buffer view";
		}
		return {};
	}

	Result<Bytes, String> viewOf(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		const cgltf_buffer_view* view_,
		const char* what_
	) {
		if (view_ == nullptr) {
			return fail(std::format("{} has no buffer view", what_));
		}
		return viewBytes(data_, buffers_, *view_);
	}

	/** Calls `store_(index, bytes)` for every element the accessor defines (base, then sparse overrides). */
	template <typename Store_>
	String visit(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ref<const cgltf_accessor> accessor_,
		const u64 elementSize_,
		Store_&& store_
	) {
		if (accessor_.buffer_view != nullptr) {
			const auto view = viewBytes(data_, buffers_, *accessor_.buffer_view);
			if (not view) {
				return view.error();
			}
			const auto stride = accessor_.buffer_view->stride != 0 ? u64 { accessor_.buffer_view->stride } : elementSize_;
			if (auto bad = checkRange(*view, accessor_.offset, accessor_.count, stride, elementSize_); not bad.empty()) {
				return bad;
			}
			for (u64 i = 0; i < accessor_.count; ++i) {
				store_(i, view->data() + accessor_.offset + i * stride);
			}
		}

		if (accessor_.is_sparse) {
			const auto& sparse = accessor_.sparse;
			const auto indexType = sparse.indices_component_type;
			if (indexType != cgltf_component_type_r_8u and indexType != cgltf_component_type_r_16u and indexType != cgltf_component_type_r_32u) {
				return "sparse indices must be u8, u16 or u32";
			}
			const auto indexSize = componentSize(indexType);

			const auto indices = viewOf(data_, buffers_, sparse.indices_buffer_view, "sparse indices");
			if (not indices) {
				return indices.error();
			}
			const auto values = viewOf(data_, buffers_, sparse.values_buffer_view, "sparse values");
			if (not values) {
				return values.error();
			}
			if (auto bad = checkRange(*indices, sparse.indices_byte_offset, sparse.count, 0, indexSize); not bad.empty()) {
				return "sparse indices: " + bad;
			}
			if (auto bad = checkRange(*values, sparse.values_byte_offset, sparse.count, 0, elementSize_); not bad.empty()) {
				return "sparse values: " + bad;
			}
			for (u64 k = 0; k < sparse.count; ++k) {
				const auto target = toIndex(indices->data() + sparse.indices_byte_offset + k * indexSize, indexType);
				if (target >= accessor_.count) {
					return "sparse index past the accessor count";
				}
				store_(target, values->data() + sparse.values_byte_offset + k * elementSize_);
			}
		}
		return {};
	}
}

Result<std::span<const _::byte>, String> gltf::viewBytes(
	ref<const cgltf_data> data_,
	ref<const BufferBytes> buffers_,
	ref<const cgltf_buffer_view> view_
) {
	if (view_.has_meshopt_compression) {
		// shortcut: part A refuses compressed views, part B decodes them here
		return fail("buffer view is meshopt compressed");
	}
	if (view_.buffer == nullptr) {
		return fail("buffer view has no buffer");
	}
	const auto index = static_cast<u64>(view_.buffer - data_.buffers);
	if (index >= buffers_.size()) {
		return fail("buffer view points at an unknown buffer");
	}
	const auto whole = buffers_[index];
	if (view_.offset > whole.size() or view_.size > whole.size() - view_.offset) {
		return fail("buffer view runs past its buffer");
	}
	return whole.subspan(view_.offset, view_.size);
}

Result<Vector<f32>, String> gltf::readFloats(
	ref<const cgltf_data> data_,
	ref<const BufferBytes> buffers_,
	ref<const cgltf_accessor> accessor_
) {
	const auto components = static_cast<u64>(cgltf_num_components(accessor_.type));
	const auto size = componentSize(accessor_.component_type);
	if (size == 0 or components == 0) {
		return fail("unsupported accessor type");
	}
	if ((accessor_.type == cgltf_type_mat2 or accessor_.type == cgltf_type_mat3) and size < 4) {
		return fail("padded matrix layouts are unsupported");
	}
	// shortcut: fixed import cap, derive from a memory budget when import gets one
	if (accessor_.count > (u64 { 1 } << 28) / components) {
		return fail("accessor count is too large");
	}

	auto out = Vector<f32>(accessor_.count * components, 0.F);
	const auto error = visit(data_, buffers_, accessor_, size * components, [&](const u64 i_, const _::byte* at_) {
		for (u64 c = 0; c < components; ++c) {
			out[i_ * components + c] = toFloat(at_ + c * size, accessor_.component_type, accessor_.normalized != 0);
		}
	});
	if (not error.empty()) {
		return fail(error);
	}
	return out;
}

Result<Vector<u32>, String> gltf::readIndices(
	ref<const cgltf_data> data_,
	ref<const BufferBytes> buffers_,
	ref<const cgltf_accessor> accessor_
) {
	const auto type = accessor_.component_type;
	if (accessor_.type != cgltf_type_scalar or (type != cgltf_component_type_r_8u and type != cgltf_component_type_r_16u and type != cgltf_component_type_r_32u)) {
		return fail("indices must be scalar u8, u16 or u32");
	}
	// shortcut: fixed import cap, derive from a memory budget when import gets one
	if (accessor_.count > (u64 { 1 } << 28)) {
		return fail("accessor count is too large");
	}

	auto out = Vector<u32>(accessor_.count, 0u);
	const auto error = visit(data_, buffers_, accessor_, componentSize(type), [&](const u64 i_, const _::byte* at_) {
		out[i_] = toIndex(at_, type);
	});
	if (not error.empty()) {
		return fail(error);
	}
	return out;
}
