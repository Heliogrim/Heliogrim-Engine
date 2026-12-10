#include "GltfTranslator.hpp"

#include <Engine.Common/String/Utf8String.hpp>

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
		void operator()(ptr<cgltf_data> data_) const noexcept { cgltf_free(data_); }
	};

	using DataPtr = uptr<cgltf_data, DataDeleter>;

	Diagnostic located(engine::diag::DiagnosticBuilder diagnostic_, ref<const fs::Path> source_, String record_);

	String str(ptr<const char> text_);

	bool isDataUri(ptr<const char> uri_);

	stdfs::path mainPath(ref<const SourceSet> set_);

	Opt<stdfs::path> pathFromUtf8Bytes(ref<const String> bytes_);

	String decodeUri(ptr<const char> uri_);

	bool uriContained(ptr<const char> uri_);

	Opt<stdfs::path> resolve(ref<const SourceSet> set_, ptr<const char> uri_);

	ptr<const Vector<_::byte>> findBytes(ref<const SourceSet> set_, ref<const stdfs::path> path_);

	StringView base64Of(ptr<const char> uri_);

	bool decodeBase64(const StringView text_, ref<Vector<_::byte>> out_);

	bool decodeDataUri(ptr<const char> uri_, ref<Vector<_::byte>> out_);

	Result<DataPtr, Diagnostic> open(ref<const SourceSet> set_);

	Vector<fs::Path> dependenciesOf(ref<const SourceSet> set_, ref<const cgltf_data> data_);

	bool isTriangles(ref<const cgltf_primitive> prim_);

	[[nodiscard]] bool toTriangleList(const cgltf_primitive_type type_, ref<Vector<u32>> indices_, ref<AllocationBudget> budget_);

	ptr<const cgltf_accessor> findAttribute(ref<const cgltf_primitive> prim_, const cgltf_attribute_type type_, const cgltf_int index_);

	void decompose(ref<const cgltf_node> node_, ref<Node> out_);

	Vector<Node> buildNodes(ref<const cgltf_data> data_);

	Vector<u32> nodeOfMesh(ref<const cgltf_data> data_);

	Vector<Material> buildMaterials(
		ref<const cgltf_data> data_,
		ref<Vector<Image>> images_,
		ref<engine::diag::DiagnosticSink> sink_,
		ref<const fs::Path> source_
	);

	Result<Stream, String> streamOf(ref<const cgltf_data> data_, ref<const BufferBytes> buffers_, ref<const cgltf_accessor> acc_, ref<AllocationBudget> budget_);

	bool isFallbackOnly(ref<const cgltf_data> data_, const cgltf_size index_);

	Result<Vector<u16>, String> jointsOf(ref<const cgltf_data> data_, ref<const BufferBytes> buffers_, ref<const cgltf_accessor> acc_, ref<AllocationBudget> budget_);

	String readAttributes(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ptr<const cgltf_attribute> attributes_,
		const cgltf_size attributesCount_,
		const bool skinning_,
		ref<DenseMap<Attribute, Stream>> streams_,
		const cgltf_size count_,
		ref<AllocationBudget> budget_
	);

	Result<Vector<Skin>, String> buildSkins(ref<const cgltf_data> data_, ref<const BufferBytes> buffers_, ref<AllocationBudget> budget_);

	Result<Vector<Animation>, String> buildAnimations(ref<const cgltf_data> data_, ref<const BufferBytes> buffers_, ref<AllocationBudget> budget_);

	Result<Mesh, String> buildMesh(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ref<const cgltf_mesh> src_,
		const cgltf_size index_,
		ref<AllocationBudget> budget_,
		ref<engine::diag::DiagnosticSink> sink_,
		ref<const fs::Path> source_
	);

	bool texCoordsFit(ref<const cgltf_primitive> prim_);
}

ref<const TranslatorInfo> GltfTranslator::info() const noexcept {
	constexpr static auto extensions = std::array<StringView, 2> { "gltf", "glb" };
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

Result<NeutralScene, Diagnostic> GltfTranslator::translate(
	ref<const SourceSet> source_,
	ref<const ImportSettings>,
	ref<engine::diag::DiagnosticSink> sink_
) const {
	auto opened = open(source_);
	if (not opened) { return Unexpected<Diagnostic> { opened.error() }; }
	auto& data = **opened;

	if (cgltf_validate(&data) != cgltf_result_success) {
		return FAIL("source-unreadable", "the glTF document failed validation");
	}

	auto budget = AllocationBudget {};
	BufferBytes buffers(data.buffers_count);
	auto owned = Vector<Vector<_::byte>> {};
	owned.reserve(data.buffers_count);
	for (cgltf_size i = 0; i < data.buffers_count; ++i) {
		const auto& buffer = data.buffers[i];
		if (buffer.uri == nullptr and isFallbackOnly(data, i)) {
			continue;
		}
		if (buffer.uri == nullptr) {
			// only the first buffer can be the GLB BIN chunk
			if (i != 0 or data.bin == nullptr) { return FAIL("source-unreadable", std::format("buffer {} has no uri and no BIN chunk", i)); }
			buffers[i] = Bytes { reinterpret_cast<ptr<const _::byte>>(data.bin), data.bin_size };
		} else if (isDataUri(buffer.uri)) {
			const auto text = base64Of(buffer.uri);
			// the decoded size is at most 3/4 of the text; refuse a declared size far above it before cgltf allocates
			if (text.size() / 4 * 3 < buffer.size) {
				return FAIL("source-unreadable", "buffer is larger than its data uri");
			}
			if (not budget.charge(buffer.size)) { return FAIL("part-invalid", "allocation budget exceeded"); }
			auto* raw = static_cast<ptr<void>>(nullptr);
			auto options = cgltf_options {};
			if (text.empty() or cgltf_load_buffer_base64(&options, buffer.size, text.data(), &raw) != cgltf_result_success) {
				return FAIL("source-unreadable", "bad data uri in a buffer");
			}
			const auto* first = static_cast<ptr<const _::byte>>(raw);
			owned.emplace_back(first, first + buffer.size);
			std::free(raw);
			buffers[i] = Bytes { owned.back() };
		} else {
			const auto path = resolve(source_, buffer.uri);
			if (not path.has_value()) { return FAIL("source-unreadable", "a buffer uri is not valid UTF-8"); }

			const auto* found = findBytes(source_, *path);
			if (found == nullptr) {
				const auto shown = toUtf8(*path);
				if (not shown.has_value()) { return FAIL("source-unreadable", "a buffer path is not valid UTF-8"); }

				return FAIL("source-missing", std::format("{} is not in the source set", toByteString(*shown)));
			}

			buffers[i] = Bytes { *found };
		}
		if (buffers[i].size() < buffer.size) {
			return FAIL("source-unreadable", std::format("buffer {} is shorter than its declared length", i));
		}
	}

	auto decoded = Vector<Vector<_::byte>> {};
	if (const auto error = decodeMeshoptViews(data, buffers, decoded, budget); not error.empty()) {
		if (budget.exceeded) { return FAIL("part-invalid", error); }
		return FAIL("source-unreadable", error);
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
			if (not budget.charge(bytes->size())) { return FAIL("part-invalid", "allocation budget exceeded"); }
			image.embedded.assign(bytes->begin(), bytes->end());
		} else if (isDataUri(src.uri)) {
			if (not budget.charge(base64Of(src.uri).size() / 4 * 3)) { return FAIL("part-invalid", "allocation budget exceeded"); }
			if (not decodeDataUri(src.uri, image.embedded)) { return FAIL("part-invalid", "bad data uri in an image"); }
		} else if (src.uri != nullptr) {
			const auto resolved = resolve(source_, src.uri);
			auto file = resolved.has_value() ? toUtf8(*resolved) : None;
			if (not file.has_value()) { return FAIL("source-unreadable", "an image path is not valid UTF-8"); }

			image.file = ::hg::move(file).value();
		}
	}

	scene.materials = buildMaterials(data, scene.images, sink_, source_.main);
	scene.nodes = buildNodes(data);
	scene.meshes.reserve(data.meshes_count);
	for (cgltf_size i = 0; i < data.meshes_count; ++i) {
		auto mesh = buildMesh(data, buffers, data.meshes[i], i, budget, sink_, source_.main);
		if (not mesh) { return FAIL("part-invalid", std::format("mesh {}: {}", i, mesh.error())); }
		scene.meshes.push_back(std::move(mesh.value()));
	}

	auto skins = buildSkins(data, buffers, budget);
	if (not skins) { return FAIL("part-invalid", skins.error()); }
	scene.skins = std::move(skins.value());
	auto animations = buildAnimations(data, buffers, budget);
	if (not animations) { return FAIL("part-invalid", animations.error()); }
	scene.animations = std::move(animations.value());

	// the neutral Camera and Light carry only a name, so no projection or intensity is kept
	for (cgltf_size i = 0; i < data.cameras_count; ++i) { scene.cameras.push_back(Camera { {}, str(data.cameras[i].name) }); }
	for (cgltf_size i = 0; i < data.lights_count; ++i) { scene.lights.push_back(Light { {}, str(data.lights[i].name) }); }
	return scene;
}

/**/

namespace {
	/** Attaches the source as location; the diagnostic stays unlocated when the source has no UTF-8 form. */
	Diagnostic located(engine::diag::DiagnosticBuilder diagnostic_, ref<const fs::Path> source_, String record_) {
		if (auto url = source_.toUtf8(); url.has_value()) {
			return ::hg::move(diagnostic_).at(engine::diag::AssetPath { toByteString(*url), ::hg::move(record_) });
		}

		return ::hg::move(diagnostic_);
	}

	String str(ptr<const char> text_) {
		return text_ != nullptr ? String { text_ } : String {};
	}

	bool isDataUri(ptr<const char> uri_) {
		return uri_ != nullptr and StringView { uri_ }.starts_with("data:");
	}

	stdfs::path mainPath(ref<const SourceSet> set_) {
		return stdfs::path { set_.main.native() };
	}

	Opt<stdfs::path> pathFromUtf8Bytes(ref<const String> bytes_) {
		const auto text = fromByteString(bytes_);
		return text.has_value() ? pathFromUtf8(*text) : None;
	}

	/** Percent-decodes in place, then cuts at the decoded length (`cgltf_decode_uri` leaves the tail behind). */
	String decodeUri(ptr<const char> uri_) {
		auto copy = String { uri_ };
		cgltf_decode_uri(copy.data());
		copy.resize(std::strlen(copy.c_str()));
		std::ranges::replace(copy, '\\', '/');
		return copy;
	}

	/** Accepts only a relative path that stays below the folder of the main file. */
	bool uriContained(ptr<const char> uri_) {
		const auto copy = decodeUri(uri_);
		if (copy.empty() or copy.find(':') != String::npos or copy.front() == '/') {
			return false;
		}
		const auto path = pathFromUtf8Bytes(copy);
		if (not path.has_value()) {
			return false;
		}

		const auto normal = path->lexically_normal();
		return not normal.empty() and *normal.begin() != "..";
	}

	Opt<stdfs::path> resolve(ref<const SourceSet> set_, ptr<const char> uri_) {
		const auto path = pathFromUtf8Bytes(decodeUri(uri_));
		if (not path.has_value()) {
			return None;
		}

		return (mainPath(set_).parent_path() / *path).lexically_normal();
	}

	/** shortcut: linear scan with normalised comparison, index the set when sources grow large */
	ptr<const Vector<_::byte>> findBytes(ref<const SourceSet> set_, ref<const stdfs::path> path_) {
		const auto wanted = path_.lexically_normal();
		for (const auto& entry : set_.bytes) {
			if (stdfs::path { entry.first.native() }.lexically_normal() == wanted) {
				return &entry.second;
			}
		}
		return nullptr;
	}

	/** The text after `;base64,`, or empty when the header is something else. */
	StringView base64Of(ptr<const char> uri_) {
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

	bool decodeDataUri(ptr<const char> uri_, ref<Vector<_::byte>> out_) {
		const auto text = base64Of(uri_);
		return not text.empty() and decodeBase64(text, out_);
	}

	/** Checks that need no buffer data: containment of every uri, Draco, meshopt. */
	Result<DataPtr, Diagnostic> open(ref<const SourceSet> set_) {
		const auto* main = findBytes(set_, mainPath(set_));
		if (main == nullptr) {
			const auto shown = set_.main.toUtf8();
			if (not shown.has_value()) { return FAIL("source-unreadable", "the main source path is not valid UTF-8"); }

			return FAIL("source-missing", std::format("{} is not in the source set", toByteString(*shown)));
		}

		auto options = cgltf_options {};
		auto* raw = static_cast<ptr<cgltf_data>>(nullptr);
		if (cgltf_parse(&options, main->data(), main->size(), &raw) != cgltf_result_success) {
			return FAIL("source-unreadable", "not a readable glTF document");
		}
		auto data = DataPtr { raw };

		for (cgltf_size i = 0; i < data->buffers_count; ++i) {
			const auto* uri = data->buffers[i].uri;
			if (uri != nullptr and not isDataUri(uri) and not pathFromUtf8Bytes(decodeUri(uri)).has_value()) {
				return FAIL("source-unreadable", "a buffer uri is not valid UTF-8");
			}

			if (uri != nullptr and not isDataUri(uri) and not uriContained(uri)) {
				return FAIL("uri-outside-source", std::format("buffer uri '{}' leaves the source folder", uri));
			}
		}
		for (cgltf_size i = 0; i < data->images_count; ++i) {
			const auto* uri = data->images[i].uri;
			if (uri != nullptr and not isDataUri(uri) and not pathFromUtf8Bytes(decodeUri(uri)).has_value()) {
				return FAIL("source-unreadable", "an image uri is not valid UTF-8");
			}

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
			if (const auto path = uri != nullptr and not isDataUri(uri) ? resolve(set_, uri) : None; path.has_value()) {
				deps.emplace_back(*path);
			}
		}
		for (cgltf_size i = 0; i < data_.images_count; ++i) {
			const auto* uri = data_.images[i].uri;
			if (const auto path = uri != nullptr and not isDataUri(uri) ? resolve(set_, uri) : None; path.has_value()) {
				deps.emplace_back(*path);
			}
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
	[[nodiscard]] bool toTriangleList(const cgltf_primitive_type type_, ref<Vector<u32>> indices_, ref<AllocationBudget> budget_) {
		if (type_ == cgltf_primitive_type_triangles) { return true; }
		if (indices_.size() > 2 and not budget_.charge((indices_.size() - 2) * 3 * sizeof(u32))) { return false; }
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
		return true;
	}

	ptr<const cgltf_accessor> findAttribute(ref<const cgltf_primitive> prim_, const cgltf_attribute_type type_, const cgltf_int index_) {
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
			if (src.skin != nullptr) { node.skin = static_cast<u32>(src.skin - data_.skins); }
			if (src.camera != nullptr) { node.camera = static_cast<u32>(src.camera - data_.cameras); }
			if (src.light != nullptr) { node.light = static_cast<u32>(src.light - data_.lights); }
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

	Vector<Material> buildMaterials(
		ref<const cgltf_data> data_,
		ref<Vector<Image>> images_,
		ref<engine::diag::DiagnosticSink> sink_,
		ref<const fs::Path> source_
	) {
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

			const auto addSlot = [&](ptr<const char> name_, ref<const cgltf_texture_view> view_, const ImageUsage usage_) {
				if (view_.texture == nullptr or view_.texture->image == nullptr) { return; }
				// a negative texCoord (unreferenced materials escape texCoordsFit) drops the slot
				if (view_.texcoord < 0) {
					sink_.emit(located(
						Diagnostic::warning(
							codes::imp("part-invalid"),
							std::format("material '{}': texture slot '{}' has a negative texCoord and was dropped", mat.name, name_)
						),
						source_,
						std::format("materials/{}", mat.name)
					));
					return;
				}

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

	Result<Stream, String> streamOf(ref<const cgltf_data> data_, ref<const BufferBytes> buffers_, ref<const cgltf_accessor> acc_, ref<AllocationBudget> budget_) {
		auto floats = readFloats(data_, buffers_, acc_, budget_);
		if (not floats) { return Unexpected<String> { floats.error() }; }
		return Stream { static_cast<u8>(cgltf_num_components(acc_.type)), std::move(floats.value()) };
	}

	/** A uri-less buffer a meshopt extension marks `fallback: true` carries no bytes, and only uncompressed readers would use it. */
	bool isFallbackOnly(ref<const cgltf_data> data_, const cgltf_size index_) {
		if (index_ == 0 and data_.bin != nullptr) { return false; }
		if (not isMeshoptFallback(data_.buffers[index_])) { return false; }
		return std::ranges::none_of(std::span { data_.buffer_views, data_.buffer_views_count }, [&](ref<const cgltf_buffer_view> view_) {
			return view_.buffer == &data_.buffers[index_] and not isMeshoptView(view_);
		});
	}

	Result<Vector<u16>, String> jointsOf(ref<const cgltf_data> data_, ref<const BufferBytes> buffers_, ref<const cgltf_accessor> acc_, ref<AllocationBudget> budget_) {
		if (acc_.normalized != 0 or (acc_.component_type != cgltf_component_type_r_8u and acc_.component_type != cgltf_component_type_r_16u)) {
			return Unexpected<String> { "joint indices must be non-normalised u8 or u16" };
		}
		auto floats = readFloats(data_, buffers_, acc_, budget_);
		if (not floats) { return Unexpected<String> { floats.error() }; }
		if (not budget_.charge(floats->size() * sizeof(u16))) { return Unexpected<String> { "allocation budget exceeded" }; }
		auto out = Vector<u16> {};
		out.reserve(floats->size());
		for (const auto f : *floats) { out.push_back(static_cast<u16>(f)); }
		return out;
	}

	/** Reads one attribute set (primitive or morph target) into `streams_`; every stream must have `count_` elements. Joints and weights only read when `skinning_`. */
	String readAttributes(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ptr<const cgltf_attribute> attributes_,
		const cgltf_size attributesCount_,
		const bool skinning_,
		ref<DenseMap<Attribute, Stream>> streams_,
		const cgltf_size count_,
		ref<AllocationBudget> budget_
	) {
		// refuse the whole set up front, so a sum over the budget fails before the first big allocation
		auto total = u64 { 0 };
		for (cgltf_size i = 0; i < attributesCount_; ++i) {
			if (attributes_[i].data != nullptr) {
				total += static_cast<u64>(attributes_[i].data->count) * cgltf_num_components(attributes_[i].data->type) * sizeof(f32);
			}
		}
		if (total > budget_.remaining) {
			budget_.exceeded = true;
			return "allocation budget exceeded";
		}

		for (cgltf_size i = 0; i < attributesCount_; ++i) {
			const auto& attr = attributes_[i];
			if (attr.data == nullptr) { continue; }
			auto target = Attribute::ePosition;
			switch (attr.type) {
				case cgltf_attribute_type_position: target = Attribute::ePosition; break;
				case cgltf_attribute_type_normal: target = Attribute::eNormal; break;
				case cgltf_attribute_type_tangent: target = Attribute::eTangent; break;
				case cgltf_attribute_type_texcoord:
					if (attr.index < 0 or attr.index > 3) { continue; }
					target = static_cast<Attribute>(static_cast<u8>(Attribute::eUv0) + attr.index);
					break;
				case cgltf_attribute_type_color:
					if (attr.index != 0) { continue; }
					target = Attribute::eColour0;
					break;
				case cgltf_attribute_type_joints:
					if (not skinning_ or attr.index < 0 or attr.index > 1) { continue; }
					target = attr.index == 0 ? Attribute::eJoints0 : Attribute::eJoints1;
					break;
				case cgltf_attribute_type_weights:
					if (not skinning_ or attr.index < 0 or attr.index > 1) { continue; }
					target = attr.index == 0 ? Attribute::eWeights0 : Attribute::eWeights1;
					break;
				default: continue;
			}
			if (attr.data->count != count_) { return "attribute count differs from POSITION"; }
			if (target == Attribute::eJoints0 or target == Attribute::eJoints1) {
				auto joints = jointsOf(data_, buffers_, *attr.data, budget_);
				if (not joints) { return joints.error(); }
				streams_.insert_or_assign(target, Stream { static_cast<u8>(cgltf_num_components(attr.data->type)), std::move(joints.value()) });
				continue;
			}
			auto stream = streamOf(data_, buffers_, *attr.data, budget_);
			if (not stream) { return stream.error(); }
			streams_.insert_or_assign(target, std::move(stream.value()));
		}
		return {};
	}

	Result<Vector<Skin>, String> buildSkins(ref<const cgltf_data> data_, ref<const BufferBytes> buffers_, ref<AllocationBudget> budget_) {
		auto out = Vector<Skin> {};
		for (cgltf_size i = 0; i < data_.skins_count; ++i) {
			const auto& src = data_.skins[i];
			auto skin = Skin {};
			skin.name = str(src.name);
			for (cgltf_size j = 0; j < src.joints_count; ++j) {
				skin.joints.push_back(static_cast<u32>(src.joints[j] - data_.nodes));
			}
			if (src.inverse_bind_matrices != nullptr) {
				const auto& acc = *src.inverse_bind_matrices;
				if (acc.type != cgltf_type_mat4 or acc.count < src.joints_count) { return Unexpected<String> { "inverse bind matrices do not match the joints" }; }
				auto floats = readFloats(data_, buffers_, acc, budget_);
				if (not floats) { return Unexpected<String> { floats.error() }; }
				for (cgltf_size j = 0; j < src.joints_count; ++j) {
					const auto* m = floats->data() + j * 16;
					skin.inverseBind.push_back(
						math::mat4 {
							math::vec4 { m[0], m[1], m[2], m[3] }, math::vec4 { m[4], m[5], m[6], m[7] },
							math::vec4 { m[8], m[9], m[10], m[11] }, math::vec4 { m[12], m[13], m[14], m[15] }
						}
					);
				}
			} else {
				skin.inverseBind.assign(src.joints_count, math::mat4 { 1.F });
			}
			out.push_back(std::move(skin));
		}
		return out;
	}

	/** Cubic channels keep three values per key (in-tangent, value, out-tangent), as written. */
	Result<Vector<Animation>, String> buildAnimations(ref<const cgltf_data> data_, ref<const BufferBytes> buffers_, ref<AllocationBudget> budget_) {
		auto out = Vector<Animation> {};
		for (cgltf_size i = 0; i < data_.animations_count; ++i) {
			const auto& src = data_.animations[i];
			auto clip = Animation {};
			clip.name = str(src.name);
			for (cgltf_size c = 0; c < src.channels_count; ++c) {
				const auto& ch = src.channels[c];
				if (ch.target_node == nullptr or ch.sampler == nullptr or ch.sampler->input == nullptr or ch.sampler->output == nullptr) { continue; }
				auto channel = AnimationChannel {};
				channel.node = static_cast<u32>(ch.target_node - data_.nodes);
				switch (ch.target_path) {
					case cgltf_animation_path_type_translation: channel.path = AnimationPath::eTranslation; break;
					case cgltf_animation_path_type_rotation: channel.path = AnimationPath::eRotation; break;
					case cgltf_animation_path_type_scale: channel.path = AnimationPath::eScale; break;
					case cgltf_animation_path_type_weights: channel.path = AnimationPath::eMorphWeights; break;
					default: continue;
				}
				channel.interpolation = ch.sampler->interpolation == cgltf_interpolation_type_step ? Interpolation::eStep :
					ch.sampler->interpolation == cgltf_interpolation_type_cubic_spline ? Interpolation::eCubic : Interpolation::eLinear;
				const auto& input = *ch.sampler->input;
				if (input.type != cgltf_type_scalar or input.component_type != cgltf_component_type_r_32f) {
					return Unexpected<String> { "animation input must be a SCALAR float accessor" };
				}
				// shortcut: input times not checked for monotonic order; validate when W49.5 writes clips
				// output counts against the interpolation are enforced by cgltf_validate
				auto times = readFloats(data_, buffers_, input, budget_);
				if (not times) { return Unexpected<String> { times.error() }; }
				auto values = readFloats(data_, buffers_, *ch.sampler->output, budget_);
				if (not values) { return Unexpected<String> { values.error() }; }
				channel.times = std::move(times.value());
				channel.values = std::move(values.value());
				clip.channels.push_back(std::move(channel));
			}
			out.push_back(std::move(clip));
		}
		return out;
	}

	Result<Mesh, String> buildMesh(
		ref<const cgltf_data> data_,
		ref<const BufferBytes> buffers_,
		ref<const cgltf_mesh> src_,
		const cgltf_size index_,
		ref<AllocationBudget> budget_,
		ref<engine::diag::DiagnosticSink> sink_,
		ref<const fs::Path> source_
	) {
		auto mesh = Mesh {};
		mesh.name = str(src_.name);
		for (cgltf_size p = 0; p < src_.primitives_count; ++p) {
			const auto& prim = src_.primitives[p];
			const auto* position = findAttribute(prim, cgltf_attribute_type_position, 0);
			if (not isTriangles(prim) or position == nullptr) {
				sink_.emit(located(
					Diagnostic::warning(
						codes::imp("part-invalid"),
						std::format("mesh '{}': primitive {} is not triangles or has no POSITION and was skipped", mesh.name, p)
					),
					source_,
					std::format("meshes/{}/primitives/{}", mesh.name.empty() ? std::to_string(index_) : mesh.name, p)
				));
				continue;
			}

			if (not texCoordsFit(prim)) { return Unexpected<String> { "material texCoord names a TEXCOORD set the primitive lacks" }; }

			auto out = Mesh::Primitive {};
			if (auto bad = readAttributes(data_, buffers_, prim.attributes, prim.attributes_count, true, out.streams, position->count, budget_); not bad.empty()) {
				return Unexpected<String> { std::move(bad) };
			}
			for (cgltf_size t = 0; t < prim.targets_count; ++t) {
				auto morph = MorphTarget {};
				if (t < src_.target_names_count and src_.target_names[t] != nullptr) { morph.name = str(src_.target_names[t]); }
				if (auto bad = readAttributes(data_, buffers_, prim.targets[t].attributes, prim.targets[t].attributes_count, false, morph.streams, position->count, budget_); not bad.empty()) {
					return Unexpected<String> { std::move(bad) };
				}
				out.morphs.push_back(std::move(morph));
			}

			if (prim.indices != nullptr) {
				auto indices = readIndices(data_, buffers_, *prim.indices, budget_);
				if (not indices) { return Unexpected<String> { indices.error() }; }
				out.indices = std::move(indices.value());
				for (const auto index : out.indices) {
					if (index >= position->count) { return Unexpected<String> { "index past the vertex count" }; }
				}
			} else {
				if (not budget_.charge(position->count * sizeof(u32))) { return Unexpected<String> { "allocation budget exceeded" }; }
				out.indices.resize(position->count);
				for (u32 k = 0; k < out.indices.size(); ++k) { out.indices[k] = k; }
			}
			if (not toTriangleList(prim.type, out.indices, budget_)) { return Unexpected<String> { "allocation budget exceeded" }; }
			if (out.indices.size() % 3u != 0u) { return Unexpected<String> { "index count is not a multiple of three" }; }
			out.materialSlot = prim.material != nullptr ? static_cast<u32>(prim.material - data_.materials) : noIndex;
			mesh.primitives.push_back(std::move(out));
		}
		return mesh;
	}

	/** A material texCoord must not be negative, nor name a TEXCOORD_0..3 stream the primitive lacks (a primitive with none ignores textures). */
	bool texCoordsFit(ref<const cgltf_primitive> prim_) {
		if (prim_.material == nullptr) { return true; }
		auto kept = std::array<bool, 4> {};
		auto any = false;
		for (cgltf_size i = 0; i < prim_.attributes_count; ++i) {
			const auto& attr = prim_.attributes[i];
			if (attr.type == cgltf_attribute_type_texcoord and attr.data != nullptr and attr.index >= 0 and attr.index <= 3) {
				kept[static_cast<size_t>(attr.index)] = true;
				any = true;
			}
		}

		const auto& mat = *prim_.material;
		const auto fits = [&](ref<const cgltf_texture_view> view_) {
			return view_.texture == nullptr or (view_.texcoord >= 0 and (not any or (view_.texcoord <= 3 and kept[static_cast<size_t>(view_.texcoord)])));
		};
		return fits(mat.normal_texture) and fits(mat.occlusion_texture) and fits(mat.emissive_texture) and
			fits(mat.pbr_metallic_roughness.base_color_texture) and fits(mat.pbr_metallic_roughness.metallic_roughness_texture) and
			fits(mat.pbr_specular_glossiness.diffuse_texture);
	}
}

#undef FAIL
