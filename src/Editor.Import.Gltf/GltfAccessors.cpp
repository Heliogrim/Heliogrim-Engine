#include "GltfAccessors.hpp"

#include <meshoptimizer.h>

import Engine.Common;
import std;

using namespace hg::editor::import;
using namespace hg::editor::import::gltf;
using namespace hg;

namespace {
	using Bytes = std::span<const _::byte>;

	struct Meshopt {
		u64 buffer = 0;
		u64 offset = 0;
		u64 size = 0;
		u64 stride = 0;
		u64 count = 0;
		/** 0 attributes, 1 triangles, 2 indices. */
		u32 mode = 0;
		/** 0 none, 1 octahedral, 2 quaternion, 3 exponential, 4 colour. */
		u32 filter = 0;
	};

	Unexpected<String> fail(const String message_);

	u64 componentSize(const cgltf_component_type type_);

	template <typename Value_>
	Value_ load(ptr<const _::byte> at_);

	f32 toFloat(ptr<const _::byte> at_, const cgltf_component_type type_, const bool normalised_);

	u32 toIndex(ptr<const _::byte> at_, const cgltf_component_type type_);

	String checkRange(const Bytes whole_, const u64 offset_, const u64 count_, const u64 stride_, const u64 elementSize_);

	ptr<const cgltf_extension> khrMeshopt(ref<const cgltf_buffer_view> view_);

	StringView jsonValue(const StringView json_, const StringView key_);

	bool jsonNumber(const StringView json_, const StringView key_, ref<u64> out_, const bool required_);

	bool readMeshopt(ref<const cgltf_data> data_, ref<const cgltf_buffer_view> view_, ref<Meshopt> out_);

	bool isMeshopt(ref<const cgltf_buffer_view> view_);

	Result<Bytes, String> viewOf(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ptr<const cgltf_buffer_view> view_,
		ptr<const char> what_
	);

	template <typename Store_>
	String visit(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ref<const cgltf_accessor> accessor_,
		const u64 elementSize_,
		Store_&& store_
	);
}

bool AllocationBudget::charge(const u64 bytes_) {
	if (bytes_ > remaining) {
		exceeded = true;
		return false;
	}
	remaining -= bytes_;
	return true;
}

Result<std::span<const _::byte>, String> gltf::viewBytes(
	ref<const cgltf_data> data_,
	ref<const BufferBytes> buffers_,
	ref<const cgltf_buffer_view> view_
) {
	if (isMeshopt(view_)) {
		// decodeMeshoptViews stored the result past the real buffers, one slot per view
		const auto slot = data_.buffers_count + static_cast<u64>(&view_ - data_.buffer_views);
		if (slot >= buffers_.size() or buffers_[slot].size() != view_.size) {
			return fail("meshopt buffer view was not decoded");
		}
		return buffers_[slot];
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

bool gltf::isMeshoptView(ref<const cgltf_buffer_view> view_) {
	return isMeshopt(view_);
}

bool gltf::isMeshoptFallback(ref<const cgltf_buffer> buffer_) {
	for (cgltf_size i = 0; i < buffer_.extensions_count; ++i) {
		const auto& ext = buffer_.extensions[i];
		if (ext.name == nullptr or ext.data == nullptr) { continue; }
		const auto name = StringView { ext.name };
		if ((name == "EXT_meshopt_compression" or name == "KHR_meshopt_compression") and jsonValue(StringView { ext.data }, "fallback") == "true") {
			return true;
		}
	}
	return false;
}

String gltf::decodeMeshoptViews(
	ref<const cgltf_data> data_,
	ref<BufferBytes> buffers_,
	ref<Vector<Vector<_::byte>>> storage_,
	ref<AllocationBudget> budget_
) {
	const auto realBuffers = data_.buffers_count;
	buffers_.resize(realBuffers + data_.buffer_views_count);
	storage_.clear();
	storage_.reserve(data_.buffer_views_count);

	for (cgltf_size v = 0; v < data_.buffer_views_count; ++v) {
		const auto& view = data_.buffer_views[v];
		if (not isMeshopt(view)) {
			continue;
		}
		auto mc = Meshopt {};
		if (not readMeshopt(data_, view, mc)) {
			return "unreadable meshopt compression description";
		}
		if (mc.buffer >= realBuffers or mc.offset > buffers_[mc.buffer].size() or mc.size > buffers_[mc.buffer].size() - mc.offset) {
			return "meshopt source runs past its buffer";
		}
		const auto isIndex = mc.mode != 0;
		if (mc.stride == 0 or mc.count == 0 or (isIndex and mc.stride != 2 and mc.stride != 4) or
			(not isIndex and (mc.stride % 4 != 0 or mc.stride > 256)) or (mc.mode == 1 and mc.count % 3 != 0) or
			(isIndex and mc.filter != 0)) {
			return "invalid meshopt stride, count or filter";
		}
		// shortcut: fixed import cap, derive from a memory budget when import gets one
		if (mc.count > (u64 { 1 } << 28) / mc.stride) {
			return "meshopt decoded size is too large";
		}
		const auto decodedSize = mc.count * mc.stride;
		if (decodedSize != view.size) {
			return "meshopt decoded size differs from the buffer view length";
		}
		// without a view stride an accessor reads at its element size, which must be the decoded stride
		for (cgltf_size a = 0; view.stride == 0 and a < data_.accessors_count; ++a) {
			const auto& accessor = data_.accessors[a];
			if (accessor.buffer_view == &view and componentSize(accessor.component_type) * cgltf_num_components(accessor.type) != mc.stride) {
				return "meshopt stride differs from the accessor element size";
			}
		}

		if (not budget_.charge(decodedSize)) {
			return "allocation budget exceeded";
		}
		auto& out = storage_.emplace_back(decodedSize);
		const auto* source = reinterpret_cast<ptr<const unsigned char>>(buffers_[mc.buffer].data() + mc.offset);
		auto rc = 0;
		if (mc.mode == 0) {
			rc = meshopt_decodeVertexBuffer(out.data(), mc.count, mc.stride, source, mc.size);
			if (rc == 0) {
				switch (mc.filter) {
					case 1:
						if (mc.stride != 4 and mc.stride != 8) { return "octahedral filter needs stride 4 or 8"; }
						meshopt_decodeFilterOct(out.data(), mc.count, mc.stride);
						break;
					case 2:
						if (mc.stride != 8) { return "quaternion filter needs stride 8"; }
						meshopt_decodeFilterQuat(out.data(), mc.count, mc.stride);
						break;
					case 3: meshopt_decodeFilterExp(out.data(), mc.count, mc.stride); break;
					case 4:
						if (mc.stride != 4 and mc.stride != 8) { return "colour filter needs stride 4 or 8"; }
						meshopt_decodeFilterColor(out.data(), mc.count, mc.stride);
						break;
					default: break;
				}
			}
		} else if (mc.mode == 1) {
			rc = meshopt_decodeIndexBuffer(out.data(), mc.count, mc.stride, source, mc.size);
		} else {
			rc = meshopt_decodeIndexSequence(out.data(), mc.count, mc.stride, source, mc.size);
		}
		if (rc != 0) {
			return "meshopt data is corrupt";
		}
		buffers_[realBuffers + v] = std::span<const _::byte> { out };
	}
	return {};
}

Result<Vector<f32>, String> gltf::readFloats(
	ref<const cgltf_data> data_,
	ref<const BufferBytes> buffers_,
	ref<const cgltf_accessor> accessor_,
	ref<AllocationBudget> budget_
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
	if (not budget_.charge(accessor_.count * components * sizeof(f32))) {
		return fail("allocation budget exceeded");
	}

	auto out = Vector<f32>(accessor_.count * components, 0.F);
	const auto error = visit(data_, buffers_, accessor_, size * components, [&](const u64 i_, ptr<const _::byte> at_) {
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
	ref<const cgltf_accessor> accessor_,
	ref<AllocationBudget> budget_
) {
	const auto type = accessor_.component_type;
	if (accessor_.type != cgltf_type_scalar or (type != cgltf_component_type_r_8u and type != cgltf_component_type_r_16u and type != cgltf_component_type_r_32u)) {
		return fail("indices must be scalar u8, u16 or u32");
	}
	// shortcut: fixed import cap, derive from a memory budget when import gets one
	if (accessor_.count > (u64 { 1 } << 28)) {
		return fail("accessor count is too large");
	}
	if (not budget_.charge(accessor_.count * sizeof(u32))) {
		return fail("allocation budget exceeded");
	}

	auto out = Vector<u32>(accessor_.count, 0u);
	const auto error = visit(data_, buffers_, accessor_, componentSize(type), [&](const u64 i_, ptr<const _::byte> at_) {
		out[i_] = toIndex(at_, type);
	});
	if (not error.empty()) {
		return fail(error);
	}
	return out;
}

/**/

namespace {
	Unexpected<String> fail(const String message_) {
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
	Value_ load(ptr<const _::byte> at_) {
		auto value = Value_ {};
		std::memcpy(&value, at_, sizeof(Value_));
		return value;
	}

	f32 toFloat(ptr<const _::byte> at_, const cgltf_component_type type_, const bool normalised_) {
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

	u32 toIndex(ptr<const _::byte> at_, const cgltf_component_type type_) {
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


	ptr<const cgltf_extension> khrMeshopt(ref<const cgltf_buffer_view> view_) {
		for (cgltf_size i = 0; i < view_.extensions_count; ++i) {
			if (view_.extensions[i].name != nullptr and StringView { view_.extensions[i].name } == "KHR_meshopt_compression") {
				return &view_.extensions[i];
			}
		}
		return nullptr;
	}

	/** The value after `"key":`, or empty; the extension payload is flat JSON. */
	StringView jsonValue(const StringView json_, const StringView key_) {
		const auto at = json_.find(std::format("\"{}\"", key_));
		if (at == StringView::npos) {
			return {};
		}
		auto rest = json_.substr(at + key_.size() + 2);
		const auto colon = rest.find(':');
		if (colon == StringView::npos) {
			return {};
		}
		rest = rest.substr(colon + 1);
		while (not rest.empty() and (rest.front() == ' ' or rest.front() == '"')) {
			rest.remove_prefix(1);
		}
		auto end = u64 { 0 };
		while (end < rest.size() and rest[end] != ',' and rest[end] != '}' and rest[end] != '"' and rest[end] != ' ') {
			++end;
		}
		return rest.substr(0, end);
	}

	/** Parses the whole value as an unsigned integer; an absent key passes only when `required_` is false. */
	bool jsonNumber(const StringView json_, const StringView key_, ref<u64> out_, const bool required_) {
		const auto text = jsonValue(json_, key_);
		if (text.empty()) {
			return not required_;
		}
		const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), out_);
		return ec == std::errc {} and end == text.data() + text.size();
	}

	bool readMeshopt(ref<const cgltf_data> data_, ref<const cgltf_buffer_view> view_, ref<Meshopt> out_) {
		if (view_.has_meshopt_compression) {
			const auto& mc = view_.meshopt_compression;
			if (mc.buffer == nullptr or (view_.stride != 0 and mc.stride != 0 and view_.stride != mc.stride)) {
				return false;
			}
			out_.buffer = static_cast<u64>(mc.buffer - data_.buffers);
			out_.offset = mc.offset;
			out_.size = mc.size;
			out_.stride = mc.stride;
			out_.count = mc.count;
			out_.mode = mc.mode == cgltf_meshopt_compression_mode_triangles ? 1u : mc.mode == cgltf_meshopt_compression_mode_indices ? 2u : 0u;
			out_.filter = static_cast<u32>(mc.filter);
			return mc.mode != cgltf_meshopt_compression_mode_invalid;
		}

		const auto* khr = khrMeshopt(view_);
		if (khr == nullptr or khr->data == nullptr) {
			return false;
		}
		const auto json = StringView { khr->data };
		if (not jsonNumber(json, "buffer", out_.buffer, true) or not jsonNumber(json, "byteOffset", out_.offset, false) or
			not jsonNumber(json, "byteLength", out_.size, true) or not jsonNumber(json, "byteStride", out_.stride, true) or
			not jsonNumber(json, "count", out_.count, true)) {
			return false;
		}
		if (view_.stride != 0 and view_.stride != out_.stride) {
			return false;
		}
		const auto mode = jsonValue(json, "mode");
		if (mode != "ATTRIBUTES" and mode != "TRIANGLES" and mode != "INDICES") {
			return false;
		}
		out_.mode = mode == "TRIANGLES" ? 1u : mode == "INDICES" ? 2u : 0u;
		const auto filter = jsonValue(json, "filter");
		if (not filter.empty() and filter != "NONE" and filter != "OCTAHEDRAL" and filter != "QUATERNION" and filter != "EXPONENTIAL" and filter != "COLOR") {
			return false;
		}
		out_.filter = filter == "OCTAHEDRAL" ? 1u : filter == "QUATERNION" ? 2u : filter == "EXPONENTIAL" ? 3u : filter == "COLOR" ? 4u : 0u;
		return out_.buffer < data_.buffers_count;
	}

	bool isMeshopt(ref<const cgltf_buffer_view> view_) {
		return view_.has_meshopt_compression or khrMeshopt(view_) != nullptr;
	}

	Result<Bytes, String> viewOf(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ptr<const cgltf_buffer_view> view_,
		ptr<const char> what_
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
