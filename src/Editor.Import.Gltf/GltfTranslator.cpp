#include "GltfTranslator.hpp"

#include "GltfAccessors.hpp"

import Engine.Common;
import Engine.Diagnostics;
import Engine.Filesystem;
import std;

using namespace hg::editor::import;
using namespace hg::editor::import::gltf;
using namespace hg;

#define FAIL(key, message) (Unexpected<Diagnostic> { Diagnostic::error(codes::imp(key), (message)) })

namespace {
	using Diagnostic = engine::diag::Diagnostic;
	using Bytes = std::span<const _::byte>;
	namespace stdfs = std::filesystem;

	struct DataDeleter {
		void operator()(cgltf_data* data_) const noexcept { cgltf_free(data_); }
	};

	using DataPtr = std::unique_ptr<cgltf_data, DataDeleter>;


	String str(const char* text_) {
		return text_ != nullptr ? String { text_ } : String {};
	}

	bool isDataUri(const char* uri_) {
		return uri_ != nullptr and StringView { uri_ }.starts_with("data:");
	}

	stdfs::path mainPath(ref<const SourceSet> set_) {
		return stdfs::path { set_.main.native() };
	}

	/** Percent-decodes in place, then cuts at the decoded length (`cgltf_decode_uri` leaves the tail behind). */
	String decodeUri(const char* uri_) {
		auto copy = String { uri_ };
		cgltf_decode_uri(copy.data());
		copy.resize(std::strlen(copy.c_str()));
		std::ranges::replace(copy, '\\', '/');
		return copy;
	}

	/** Accepts only a relative path that stays below the folder of the main file. */
	bool uriContained(const char* uri_) {
		const auto copy = decodeUri(uri_);
		if (copy.empty() or copy.find(':') != String::npos or copy.front() == '/') {
			return false;
		}
		const auto normal = stdfs::path { copy }.lexically_normal();
		return not normal.empty() and *normal.begin() != "..";
	}

	stdfs::path resolve(ref<const SourceSet> set_, const char* uri_) {
		return (mainPath(set_).parent_path() / stdfs::path { decodeUri(uri_) }).lexically_normal();
	}

	/** shortcut: linear scan with normalised comparison, index the set when sources grow large */
	const Vector<_::byte>* findBytes(ref<const SourceSet> set_, ref<const stdfs::path> path_) {
		const auto wanted = path_.lexically_normal();
		for (const auto& entry : set_.bytes) {
			if (stdfs::path { entry.first.native() }.lexically_normal() == wanted) {
				return &entry.second;
			}
		}
		return nullptr;
	}

	/** The text after `;base64,`, or empty when the header is something else. */
	StringView base64Of(const char* uri_) {
		const auto uri = StringView { uri_ };
		const auto at = uri.find(";base64,");
		return at == StringView::npos ? StringView {} : uri.substr(at + 8);
	}

	/** Strict standard-alphabet decoder: padded to a multiple of four, nothing after `=`, no stray bits. */
	bool decodeBase64(const StringView text_, ref<Vector<_::byte>> out_) {
		constexpr auto alphabet = StringView { "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/" };
		if (text_.size() % 4 != 0) {
			return false;
		}
		auto acc = u32 { 0 };
		auto bits = s32 { 0 };
		auto padding = s32 { 0 };
		out_.reserve(text_.size() / 4 * 3);
		for (const auto c : text_) {
			if (c == '=') {
				if (++padding > 2) {
					return false;
				}
				continue;
			}
			const auto v = alphabet.find(c);
			if (padding != 0 or v == StringView::npos) {
				return false;
			}
			acc = (acc << 6u) | static_cast<u32>(v);
			bits += 6;
			if (bits >= 8) {
				bits -= 8;
				out_.push_back(static_cast<_::byte>((acc >> static_cast<u32>(bits)) & 0xFFu));
			}
		}
		return bits < 6 and (acc & ((1u << static_cast<u32>(bits)) - 1u)) == 0u;
	}

	bool decodeDataUri(const char* uri_, ref<Vector<_::byte>> out_) {
		const auto text = base64Of(uri_);
		return not text.empty() and decodeBase64(text, out_);
	}

	/** Checks that need no buffer data: containment of every uri, Draco, meshopt. */
	Result<DataPtr, Diagnostic> open(ref<const SourceSet> set_) {
		const auto* main = findBytes(set_, mainPath(set_));
		if (main == nullptr) {
			return FAIL("source-missing", std::format("{} is not in the source set", mainPath(set_).generic_string()));
		}

		auto options = cgltf_options {};
		auto* raw = static_cast<cgltf_data*>(nullptr);
		if (cgltf_parse(&options, main->data(), main->size(), &raw) != cgltf_result_success) {
			return FAIL("source-unreadable", "not a readable glTF document");
		}
		auto data = DataPtr { raw };

		for (cgltf_size i = 0; i < data->buffers_count; ++i) {
			const auto* uri = data->buffers[i].uri;
			if (uri != nullptr and not isDataUri(uri) and not uriContained(uri)) {
				return FAIL("uri-outside-source", std::format("buffer uri '{}' leaves the source folder", uri));
			}
		}
		for (cgltf_size i = 0; i < data->images_count; ++i) {
			const auto* uri = data->images[i].uri;
			if (uri != nullptr and not isDataUri(uri) and not uriContained(uri)) {
				return FAIL("uri-outside-source", std::format("image uri '{}' leaves the source folder", uri));
			}
		}

		// shortcut: whole-scene Draco refusal, per-mesh when Translator gets a sink
		for (cgltf_size i = 0; i < data->extensions_required_count; ++i) {
			if (StringView { data->extensions_required[i] } == "KHR_draco_mesh_compression") {
				return FAIL("compression-refused", "KHR_draco_mesh_compression is not supported");
			}
		}
		for (cgltf_size i = 0; i < data->extensions_used_count; ++i) {
			if (StringView { data->extensions_used[i] } == "KHR_draco_mesh_compression") {
				return FAIL("compression-refused", "KHR_draco_mesh_compression is not supported");
			}
		}
		for (cgltf_size m = 0; m < data->meshes_count; ++m) {
			for (cgltf_size p = 0; p < data->meshes[m].primitives_count; ++p) {
				if (data->meshes[m].primitives[p].has_draco_mesh_compression) {
					return FAIL("compression-refused", "KHR_draco_mesh_compression is not supported");
				}
			}
		}
		return data;
	}

	Vector<fs::Path> dependenciesOf(ref<const SourceSet> set_, ref<const cgltf_data> data_) {
		auto deps = Vector<fs::Path> {};
		for (cgltf_size i = 0; i < data_.buffers_count; ++i) {
			const auto* uri = data_.buffers[i].uri;
			if (uri != nullptr and not isDataUri(uri)) { deps.push_back(fs::Path { resolve(set_, uri) }); }
		}
		for (cgltf_size i = 0; i < data_.images_count; ++i) {
			const auto* uri = data_.images[i].uri;
			if (uri != nullptr and not isDataUri(uri)) { deps.push_back(fs::Path { resolve(set_, uri) }); }
		}
		auto unique = Vector<fs::Path> {};
		for (auto& dep : deps) {
			if (std::ranges::find(unique, dep) == unique.end()) { unique.push_back(std::move(dep)); }
		}
		return unique;
	}

	bool isTriangles(ref<const cgltf_primitive> prim_) {
		return prim_.type == cgltf_primitive_type_triangles or prim_.type == cgltf_primitive_type_triangle_strip or
			prim_.type == cgltf_primitive_type_triangle_fan;
	}

	/** Rewrites strip or fan indices into a plain triangle list. */
	void toTriangleList(const cgltf_primitive_type type_, ref<Vector<u32>> indices_) {
		if (type_ == cgltf_primitive_type_triangles) { return; }
		auto list = Vector<u32> {};
		for (u64 i = 2; i < indices_.size(); ++i) {
			if (type_ == cgltf_primitive_type_triangle_fan) {
				list.insert(list.end(), { indices_[0], indices_[i - 1], indices_[i] });
			} else if (i % 2 == 0) {
				list.insert(list.end(), { indices_[i - 2], indices_[i - 1], indices_[i] });
			} else {
				list.insert(list.end(), { indices_[i - 1], indices_[i - 2], indices_[i] });
			}
		}
		indices_ = std::move(list);
	}

	const cgltf_accessor* findAttribute(ref<const cgltf_primitive> prim_, cgltf_attribute_type type_, cgltf_int index_) {
		for (cgltf_size i = 0; i < prim_.attributes_count; ++i) {
			if (prim_.attributes[i].type == type_ and prim_.attributes[i].index == index_) { return prim_.attributes[i].data; }
		}
		return nullptr;
	}

	void decompose(ref<const cgltf_node> node_, ref<Node> out_) {
		if (not node_.has_matrix) {
			out_.translation = math::vec3 { node_.translation[0], node_.translation[1], node_.translation[2] };
			out_.rotation = math::quaternion_t(node_.rotation[0], node_.rotation[1], node_.rotation[2], node_.rotation[3]);
			out_.scale = math::vec3 { node_.scale[0], node_.scale[1], node_.scale[2] };
			return;
		}

		const auto* m = node_.matrix;
		auto s = std::array<f32, 3> {};
		out_.translation = math::vec3 { m[12], m[13], m[14] };
		for (auto c = s32 { 0 }; c < 3; ++c) {
			s[c] = std::sqrt(m[c * 4] * m[c * 4] + m[c * 4 + 1] * m[c * 4 + 1] + m[c * 4 + 2] * m[c * 4 + 2]);
		}
		const f32 det = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) + m[8] * (m[1] * m[6] - m[2] * m[5]);
		if (det < 0.F) { s[0] = -s[0]; }
		if (s[0] == 0.F or s[1] == 0.F or s[2] == 0.F) {
			out_.scale = math::vec3 { s[0], s[1], s[2] };
			return;
		}
		const auto r = [&](const s32 row_, const s32 col_) { return s[col_] != 0.F ? m[col_ * 4 + row_] / s[col_] : 0.F; };

		auto x = 0.F, y = 0.F, z = 0.F, w = 1.F;
		if (const f32 trace = r(0, 0) + r(1, 1) + r(2, 2); trace > 0.F) {
			const f32 k = std::sqrt(trace + 1.F) * 2.F;
			w = .25F * k; x = (r(2, 1) - r(1, 2)) / k; y = (r(0, 2) - r(2, 0)) / k; z = (r(1, 0) - r(0, 1)) / k;
		} else if (r(0, 0) > r(1, 1) and r(0, 0) > r(2, 2)) {
			const f32 k = std::sqrt(1.F + r(0, 0) - r(1, 1) - r(2, 2)) * 2.F;
			w = (r(2, 1) - r(1, 2)) / k; x = .25F * k; y = (r(0, 1) + r(1, 0)) / k; z = (r(0, 2) + r(2, 0)) / k;
		} else if (r(1, 1) > r(2, 2)) {
			const f32 k = std::sqrt(1.F + r(1, 1) - r(0, 0) - r(2, 2)) * 2.F;
			w = (r(0, 2) - r(2, 0)) / k; x = (r(0, 1) + r(1, 0)) / k; y = .25F * k; z = (r(1, 2) + r(2, 1)) / k;
		} else {
			const f32 k = std::sqrt(1.F + r(2, 2) - r(0, 0) - r(1, 1)) * 2.F;
			w = (r(1, 0) - r(0, 1)) / k; x = (r(0, 2) + r(2, 0)) / k; y = (r(1, 2) + r(2, 1)) / k; z = .25F * k;
		}
		out_.translation = math::vec3 { m[12], m[13], m[14] };
		out_.rotation = math::quaternion_t(x, y, z, w);
		out_.scale = math::vec3 { s[0], s[1], s[2] };
	}

	Vector<Node> buildNodes(ref<const cgltf_data> data_) {
		auto nodes = Vector<Node> {};
		nodes.reserve(data_.nodes_count);
		for (cgltf_size i = 0; i < data_.nodes_count; ++i) {
			const auto& src = data_.nodes[i];
			auto node = Node {};
			node.name = str(src.name);
			if (src.parent != nullptr) { node.parent = static_cast<u32>(src.parent - data_.nodes); }
			if (src.mesh != nullptr) { node.mesh = static_cast<u32>(src.mesh - data_.meshes); }
			decompose(src, node);
			nodes.push_back(std::move(node));
		}
		return nodes;
	}

	Vector<u32> nodeOfMesh(ref<const cgltf_data> data_) {
		Vector<u32> of(data_.meshes_count, noIndex);
		for (cgltf_size i = 0; i < data_.nodes_count; ++i) {
			if (data_.nodes[i].mesh != nullptr) {
				auto& slot = of[static_cast<u64>(data_.nodes[i].mesh - data_.meshes)];
				if (slot == noIndex) { slot = static_cast<u32>(i); }
			}
		}
		return of;
	}

	Vector<Material> buildMaterials(ref<const cgltf_data> data_, ref<Vector<Image>> images_) {
		auto out = Vector<Material> {};
		out.reserve(data_.materials_count);
		for (cgltf_size i = 0; i < data_.materials_count; ++i) {
			const auto& src = data_.materials[i];
			auto mat = Material {};
			mat.name = str(src.name);
			mat.alphaMode = src.alpha_mode == cgltf_alpha_mode_mask ? AlphaMode::eMask :
				src.alpha_mode == cgltf_alpha_mode_blend ? AlphaMode::eBlend : AlphaMode::eOpaque;
			mat.alphaCutoff = src.alpha_cutoff;
			mat.emissive = math::vec3 { src.emissive_factor[0], src.emissive_factor[1], src.emissive_factor[2] };
			mat.normalScale = src.normal_texture.texture != nullptr ? src.normal_texture.scale : 1.F;
			mat.occlusionStrength = src.occlusion_texture.texture != nullptr ? src.occlusion_texture.scale : 1.F;

			const auto addSlot = [&](const char* name_, ref<const cgltf_texture_view> view_, ImageUsage usage_) {
				if (view_.texture == nullptr or view_.texture->image == nullptr) { return; }
				auto slot = TextureSlot {};
				slot.image = static_cast<u32>(view_.texture->image - data_.images);
				slot.uvSet = static_cast<u32>(view_.texcoord);
				if (view_.has_transform) {
					slot.offset = math::vec2 { view_.transform.offset[0], view_.transform.offset[1] };
					slot.scale = math::vec2 { view_.transform.scale[0], view_.transform.scale[1] };
					slot.rotation = view_.transform.rotation;
				}
				if (images_[slot.image].usage == ImageUsage::eUnknown) { images_[slot.image].usage = usage_; }
				mat.textures.insert_or_assign(String { name_ }, slot);
			};

			if (src.has_pbr_specular_glossiness) {
				const auto& sg = src.pbr_specular_glossiness;
				mat.model = MaterialModel::eSpecGloss;
				mat.baseColour = math::vec4 { sg.diffuse_factor[0], sg.diffuse_factor[1], sg.diffuse_factor[2], sg.diffuse_factor[3] };
				mat.specular = math::vec3 { sg.specular_factor[0], sg.specular_factor[1], sg.specular_factor[2] };
				mat.glossiness = sg.glossiness_factor;
				addSlot("albedo", sg.diffuse_texture, ImageUsage::eColour);
			} else if (src.has_pbr_metallic_roughness) {
				const auto& mr = src.pbr_metallic_roughness;
				mat.baseColour = math::vec4 { mr.base_color_factor[0], mr.base_color_factor[1], mr.base_color_factor[2], mr.base_color_factor[3] };
				mat.metallic = mr.metallic_factor;
				mat.roughness = mr.roughness_factor;
				addSlot("albedo", mr.base_color_texture, ImageUsage::eColour);
			}
			addSlot("normal", src.normal_texture, ImageUsage::eNormal);
			if (src.has_pbr_metallic_roughness and src.pbr_metallic_roughness.metallic_roughness_texture.texture != nullptr) {
				addSlot("arm", src.pbr_metallic_roughness.metallic_roughness_texture, ImageUsage::eData);
			} else {
				addSlot("arm", src.occlusion_texture, ImageUsage::eData);
			}
			addSlot("emissive", src.emissive_texture, ImageUsage::eColour);
			out.push_back(std::move(mat));
		}
		return out;
	}

	Result<Stream, String> streamOf(ref<const cgltf_data> data_, ref<const BufferBytes> buffers_, ref<const cgltf_accessor> acc_) {
		auto floats = readFloats(data_, buffers_, acc_);
		if (not floats) { return Unexpected<String> { floats.error() }; }
		return Stream { static_cast<u8>(cgltf_num_components(acc_.type)), std::move(floats.value()) };
	}

	Result<Mesh, String> buildMesh(ref<const cgltf_data> data_, ref<const BufferBytes> buffers_, ref<const cgltf_mesh> src_) {
		auto mesh = Mesh {};
		mesh.name = str(src_.name);
		for (cgltf_size p = 0; p < src_.primitives_count; ++p) {
			const auto& prim = src_.primitives[p];
			// shortcut: skipped silently, translate has no diagnostic sink; report once Translator gets one
			const auto* position = findAttribute(prim, cgltf_attribute_type_position, 0);
			if (not isTriangles(prim) or position == nullptr) { continue; }

			auto out = Mesh::Primitive {};
			const std::pair<cgltf_attribute_type, cgltf_int> wanted[] = {
				{ cgltf_attribute_type_position, 0 }, { cgltf_attribute_type_normal, 0 }, { cgltf_attribute_type_tangent, 0 },
				{ cgltf_attribute_type_texcoord, 0 }, { cgltf_attribute_type_texcoord, 1 },
				{ cgltf_attribute_type_texcoord, 2 }, { cgltf_attribute_type_texcoord, 3 }, { cgltf_attribute_type_color, 0 }
			};
			const Attribute target[] = {
				Attribute::ePosition, Attribute::eNormal, Attribute::eTangent, Attribute::eUv0, Attribute::eUv1,
				Attribute::eUv2, Attribute::eUv3, Attribute::eColour0
			};
			for (u64 k = 0; k < 8; ++k) {
				const auto* acc = findAttribute(prim, wanted[k].first, wanted[k].second);
				if (acc == nullptr) { continue; }
				if (acc->count != position->count) { return Unexpected<String> { "attribute count differs from POSITION" }; }
				auto stream = streamOf(data_, buffers_, *acc);
				if (not stream) { return Unexpected<String> { stream.error() }; }
				out.streams.insert_or_assign(target[k], std::move(stream.value()));
			}

			if (prim.indices != nullptr) {
				auto indices = readIndices(data_, buffers_, *prim.indices);
				if (not indices) { return Unexpected<String> { indices.error() }; }
				out.indices = std::move(indices.value());
				for (const auto index : out.indices) {
					if (index >= position->count) { return Unexpected<String> { "index past the vertex count" }; }
				}
			} else {
				out.indices.resize(position->count);
				for (u32 k = 0; k < out.indices.size(); ++k) { out.indices[k] = k; }
			}
			toTriangleList(prim.type, out.indices);
			if (out.indices.size() % 3u != 0u) { return Unexpected<String> { "index count is not a multiple of three" }; }
			out.materialSlot = prim.material != nullptr ? static_cast<u32>(prim.material - data_.materials) : 0u;
			mesh.primitives.push_back(std::move(out));
		}
		return mesh;
	}
}

ref<const TranslatorInfo> GltfTranslator::info() const noexcept {
	static constexpr auto extensions = std::array<StringView, 2> { "gltf", "glb" };
	static const auto value = TranslatorInfo { "gltf", 1u, extensions, true };
	return value;
}

SettingsSchema GltfTranslator::settingsSchema() const {
	return {};
}

Result<ScenePreview, Diagnostic> GltfTranslator::preview(ref<const SourceSet> source_) const {
	auto opened = open(source_);
	if (not opened) { return Unexpected<Diagnostic> { opened.error() }; }
	const auto& data = **opened;

	auto out = ScenePreview {};
	out.exporter = str(data.asset.generator);
	out.dependencies = dependenciesOf(source_, data);

	auto light = NeutralScene {};
	light.nodes = buildNodes(data);
	light.meshes.resize(data.meshes_count);
	for (cgltf_size m = 0; m < data.meshes_count; ++m) {
		light.meshes[m].name = str(data.meshes[m].name);
		for (cgltf_size p = 0; p < data.meshes[m].primitives_count; ++p) {
			const auto& prim = data.meshes[m].primitives[p];
			const auto* position = findAttribute(prim, cgltf_attribute_type_position, 0);
			if (not isTriangles(prim) or position == nullptr) { continue; }
			out.vertices += position->count;
			const auto corners = prim.indices != nullptr ? prim.indices->count : position->count;
			out.triangles += prim.type == cgltf_primitive_type_triangles ? corners / 3u : (corners > 2u ? corners - 2u : 0u);
		}
	}
	const auto of = nodeOfMesh(data);
	out.parts = makePartKeys(PartKind::eMesh, light, std::span<const u32> { of });
	return out;
}

Result<NeutralScene, Diagnostic> GltfTranslator::translate(ref<const SourceSet> source_, ref<const ImportSettings>) const {
	auto opened = open(source_);
	if (not opened) { return Unexpected<Diagnostic> { opened.error() }; }
	auto& data = **opened;

	for (cgltf_size i = 0; i < data.buffer_views_count; ++i) {
		if (data.buffer_views[i].has_meshopt_compression) {
			// shortcut: meshopt views are refused until part B decodes them in viewBytes
			return FAIL("compression-refused", "EXT_meshopt_compression is not supported yet");
		}
	}
	if (cgltf_validate(&data) != cgltf_result_success) {
		return FAIL("source-unreadable", "the glTF document failed validation");
	}

	BufferBytes buffers(data.buffers_count);
	auto owned = Vector<Vector<_::byte>> {};
	owned.reserve(data.buffers_count);
	for (cgltf_size i = 0; i < data.buffers_count; ++i) {
		const auto& buffer = data.buffers[i];
		if (buffer.uri == nullptr) {
			// only the first buffer can be the GLB BIN chunk
			if (i != 0 or data.bin == nullptr) { return FAIL("source-unreadable", std::format("buffer {} has no uri and no BIN chunk", i)); }
			buffers[i] = Bytes { reinterpret_cast<const _::byte*>(data.bin), data.bin_size };
		} else if (isDataUri(buffer.uri)) {
			const auto text = base64Of(buffer.uri);
			// the decoded size is at most 3/4 of the text; refuse a declared size far above it before cgltf allocates
			if (text.size() / 4 * 3 < buffer.size) {
				return FAIL("source-unreadable", "buffer is larger than its data uri");
			}
			auto* raw = static_cast<void*>(nullptr);
			auto options = cgltf_options {};
			if (text.empty() or cgltf_load_buffer_base64(&options, buffer.size, text.data(), &raw) != cgltf_result_success) {
				return FAIL("source-unreadable", "bad data uri in a buffer");
			}
			const auto* first = static_cast<const _::byte*>(raw);
			owned.emplace_back(first, first + buffer.size);
			std::free(raw);
			buffers[i] = Bytes { owned.back() };
		} else {
			const auto path = resolve(source_, buffer.uri);
			const auto* found = findBytes(source_, path);
			if (found == nullptr) { return FAIL("source-missing", std::format("{} is not in the source set", path.generic_string())); }
			buffers[i] = Bytes { *found };
		}
		if (buffers[i].size() < buffer.size) {
			return FAIL("source-unreadable", std::format("buffer {} is shorter than its declared length", i));
		}
	}

	auto scene = NeutralScene {};
	scene.dependencies = dependenciesOf(source_, data);

	scene.images.resize(data.images_count);
	for (cgltf_size i = 0; i < data.images_count; ++i) {
		const auto& src = data.images[i];
		auto& image = scene.images[i];
		image.name = str(src.name);
		if (src.buffer_view != nullptr) {
			auto bytes = viewBytes(data, buffers, *src.buffer_view);
			if (not bytes) { return FAIL("part-invalid", bytes.error()); }
			image.embedded.assign(bytes->begin(), bytes->end());
		} else if (isDataUri(src.uri)) {
			if (not decodeDataUri(src.uri, image.embedded)) { return FAIL("part-invalid", "bad data uri in an image"); }
		} else if (src.uri != nullptr) {
			image.file = resolve(source_, src.uri).generic_string();
		}
	}

	scene.materials = buildMaterials(data, scene.images);
	scene.nodes = buildNodes(data);
	scene.meshes.reserve(data.meshes_count);
	for (cgltf_size i = 0; i < data.meshes_count; ++i) {
		auto mesh = buildMesh(data, buffers, data.meshes[i]);
		if (not mesh) { return FAIL("part-invalid", std::format("mesh {}: {}", i, mesh.error())); }
		scene.meshes.push_back(std::move(mesh.value()));
	}
	return scene;
}

#undef FAIL
