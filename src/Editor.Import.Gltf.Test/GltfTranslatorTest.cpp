#include "pch.h"

/**/

#include <meshoptimizer.h>

#include "Editor.Import.Gltf/GltfAccessors.hpp"

import Editor.Import;
import Editor.Import.Gltf;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Filesystem;
import std;

using namespace hg::editor::import;
using namespace hg::editor::import::gltf;
using namespace hg;

namespace GltfTranslator_ {
	using Bytes = Vector<_::byte>;

	Bytes toBytes(const StringView text_) {
		auto out = Bytes {};
		for (const auto ch : text_) {
			out.push_back(static_cast<_::byte>(ch));
		}
		return out;
	}

	template <typename Ty_>
	void append(ref<Bytes> out_, const Ty_ value_) {
		const auto* at = reinterpret_cast<ptr<const _::byte>>(&value_);
		out_.insert(out_.end(), at, at + sizeof(Ty_));
	}

	String base64(ref<const Bytes> bytes_) {
		constexpr auto alphabet = StringView { "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/" };
		auto out = String {};
		for (u64 i = 0; i < bytes_.size(); i += 3) {
			const auto rest = std::min<u64>(3, bytes_.size() - i);
			auto word = u32 { 0 };
			for (u64 k = 0; k < 3; ++k) {
				word = (word << 8) | (k < rest ? static_cast<u32>(bytes_[i + k]) : 0u);
			}
			for (u64 k = 0; k < 4; ++k) {
				out.push_back(k <= rest ? alphabet[(word >> (18 - 6 * k)) & 63u] : '=');
			}
		}
		return out;
	}

	/** Positions (0,0,0) (1,0,0) (0,1,0) at 0, u16 indices 0 1 2 at 36, padded to 44. */
	Bytes triangleBytes() {
		auto out = Bytes {};
		for (const auto v : { 0.F, 0.F, 0.F, 1.F, 0.F, 0.F, 0.F, 1.F, 0.F }) {
			append(out, v);
		}
		for (const auto i : { u16 { 0 }, u16 { 1 }, u16 { 2 }, u16 { 0 } }) {
			append(out, i);
		}
		return out;
	}

	String dataUri(ref<const Bytes> bytes_) {
		return "data:application/octet-stream;base64," + base64(bytes_);
	}

	/** `tail_` is spliced after the standard triangle members, e.g. `,"images":[...]`. */
	String triangleJson(const StringView bufferMember_, const StringView tail_ = {}, const StringView extra_ = {}, const StringView accessor_ = "\"count\":3", const StringView imageMember_ = "\"uri\":\"tex.png\"") {
		auto json = String {};
		json += R"({"asset":{"version":"2.0","generator":"unit"},)";
		json += extra_;
		json += R"("scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"Triangle","mesh":0}],)";
		json += R"("meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],)";
		json += R"("materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0},"metallicFactor":0.25}}],)";
		json += R"("textures":[{"source":0}],"images":[{)";
		json += imageMember_;
		json += R"(}],)";
		json += R"("accessors":[{"bufferView":0,"componentType":5126,)";
		json += accessor_;
		json += R"(,"type":"VEC3","min":[0,0,0],"max":[1,1,0]},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],)";
		json += R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6})";
		json += tail_;
		json += R"(],"buffers":[{)";
		json += bufferMember_;
		json += R"(,"byteLength":44}])";
		json += R"(})";
		return json;
	}

	fs::Path path(ptr<const char> text_) {
		return fs::Path { std::filesystem::path { text_ } };
	}

	SourceSet makeSet(ptr<const char> main_, ref<const String> json_) {
		auto set = SourceSet {};
		set.main = path(main_);
		set.bytes.emplace(path(main_), toBytes(json_));
		return set;
	}

	engine::diag::CollectingSink discard;

	String codeOf(ref<const Result<NeutralScene, engine::diag::Diagnostic>> result_) {
		return engine::diag::formatCode(result_.error().code()->code);
	}

	TEST(GltfTranslator, TriangleMetresYUp) {
		const auto json = triangleJson("\"uri\":\"" + dataUri(triangleBytes()) + "\"");
		const auto set = makeSet("tri.gltf", json);

		const auto scene = GltfTranslator {}.translate(set, ImportSettings {}, discard);
		ASSERT_TRUE(scene.has_value());
		ASSERT_EQ(scene->meshes.size(), 1u);
		ASSERT_EQ(scene->meshes[0].primitives.size(), 1u);

		const auto& primitive = scene->meshes[0].primitives[0];
		const auto& positions = primitive.streams.at(Attribute::ePosition);
		EXPECT_EQ(positions.components, 3u);
		EXPECT_EQ(std::get<Vector<f32>>(positions.data), (Vector<f32> { 0.F, 0.F, 0.F, 1.F, 0.F, 0.F, 0.F, 1.F, 0.F }));
		EXPECT_EQ(primitive.indices, (Vector<u32> { 0, 1, 2 }));

		ASSERT_EQ(scene->nodes.size(), 1u);
		EXPECT_EQ(scene->nodes[0].mesh, 0u);

		const auto nodeOfPart = std::array<u32, 1> { 0u };
		EXPECT_EQ(makePartKeys(PartKind::eMesh, *scene, nodeOfPart).front(), "mesh:/Triangle");

		ASSERT_EQ(scene->materials.size(), 1u);
		EXPECT_FLOAT_EQ(scene->materials[0].metallic, 0.25F);
		EXPECT_EQ(scene->materials[0].textures.at("albedo").image, 0u);
		EXPECT_EQ(scene->images[0].usage, ImageUsage::eColour);
	}

	TEST(GltfTranslator, GlbEmbeddedImage) {
		auto bin = triangleBytes();
		const auto png = Bytes { _::byte { 0x89 }, _::byte { 'P' }, _::byte { 'N' }, _::byte { 'G' }, _::byte { 0x0D }, _::byte { 0x0A }, _::byte { 0x1A }, _::byte { 0x0A } };
		bin.insert(bin.end(), png.begin(), png.end());

		auto json = triangleJson(
			R"("name":"bin")",
			R"(,{"buffer":0,"byteOffset":44,"byteLength":8})",
			{},
			"\"count\":3",
			R"("bufferView":2,"mimeType":"image/png")"
		);
		// the bin chunk is 52 bytes
		const auto at = json.rfind("\"byteLength\":44");
		json.replace(at, 15, "\"byteLength\":52");
		while (json.size() % 4 != 0) {
			json.push_back(' ');
		}

		auto glb = Bytes {};
		append(glb, u32 { 0x46546C67 });
		append(glb, u32 { 2 });
		append(glb, static_cast<u32>(12 + 8 + json.size() + 8 + bin.size()));
		append(glb, static_cast<u32>(json.size()));
		append(glb, u32 { 0x4E4F534A });
		const auto jsonBytes = toBytes(json);
		glb.insert(glb.end(), jsonBytes.begin(), jsonBytes.end());
		append(glb, static_cast<u32>(bin.size()));
		append(glb, u32 { 0x004E4942 });
		glb.insert(glb.end(), bin.begin(), bin.end());

		auto set = SourceSet {};
		set.main = path("tri.glb");
		set.bytes.emplace(path("tri.glb"), std::move(glb));

		const auto scene = GltfTranslator {}.translate(set, ImportSettings {}, discard);
		ASSERT_TRUE(scene.has_value());
		ASSERT_EQ(scene->images.size(), 1u);
		EXPECT_EQ(scene->images[0].embedded, png);
		EXPECT_TRUE(scene->images[0].file.empty());
		EXPECT_TRUE(scene->dependencies.empty());
	}

	TEST(GltfTranslator, DependenciesReported) {
		const auto json = triangleJson(R"("uri":"tri.bin")", {}, {}, "\"count\":3", R"("uri":"tex%20a.png")");
		auto set = makeSet("models/tri.gltf", json);
		set.bytes.emplace(path("models/tri.bin"), triangleBytes());
		set.bytes.emplace(path("models/tex a.png"), toBytes("png"));

		const auto expected = Vector<std::filesystem::path> { "models/tri.bin", "models/tex a.png" };

		const auto scene = GltfTranslator {}.translate(set, ImportSettings {}, discard);
		ASSERT_TRUE(scene.has_value());
		ASSERT_EQ(scene->dependencies.size(), 2u);
		for (u64 i = 0; i < 2; ++i) {
			EXPECT_EQ(std::filesystem::path { scene->dependencies[i].native() }.lexically_normal(), expected[i].lexically_normal());
		}
		EXPECT_EQ(scene->images[0].file, u8"models/tex a.png");

		const auto preview = GltfTranslator {}.preview(set);
		ASSERT_TRUE(preview.has_value());
		EXPECT_EQ(preview->exporter, "unit");
		EXPECT_EQ(preview->dependencies.size(), 2u);
		EXPECT_EQ(preview->vertices, 3u);
		EXPECT_EQ(preview->triangles, 1u);
	}

	TEST(GltfTranslator, DracoRefused) {
		const auto json = triangleJson(
			"\"uri\":\"" + dataUri(triangleBytes()) + "\"",
			{},
			R"("extensionsUsed":["KHR_draco_mesh_compression"],"extensionsRequired":["KHR_draco_mesh_compression"],)"
		);
		const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {}, discard);
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0007");
	}

	TEST(GltfTranslator, SparseAccessor) {
		auto bin = Bytes {};
		for (const auto i : { u16 { 0 }, u16 { 1 }, u16 { 2 }, u16 { 0 }, u16 { 2 }, u16 { 0 } }) {
			append(bin, i);
		}
		for (const auto v : { 5.F, 6.F, 7.F }) {
			append(bin, v);
		}
		const auto json = String {
			R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"S","mesh":0}],)"
			R"("meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}],)"
			R"("accessors":[{"componentType":5126,"count":3,"type":"VEC3","sparse":{"count":1,)"
			R"("indices":{"bufferView":1,"componentType":5123},"values":{"bufferView":2}}},)"
			R"({"bufferView":0,"componentType":5123,"count":3,"type":"SCALAR"}],)"
			R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":6},{"buffer":0,"byteOffset":8,"byteLength":2},{"buffer":0,"byteOffset":12,"byteLength":12}],)"
			R"("buffers":[{"uri":")" +
			dataUri(bin) + R"(","byteLength":24}]})"
		};

		const auto scene = GltfTranslator {}.translate(makeSet("s.gltf", json), ImportSettings {}, discard);
		ASSERT_TRUE(scene.has_value());
		const auto& positions = scene->meshes.at(0).primitives.at(0).streams.at(Attribute::ePosition);
		EXPECT_EQ(std::get<Vector<f32>>(positions.data), (Vector<f32> { 0.F, 0.F, 0.F, 0.F, 0.F, 0.F, 5.F, 6.F, 7.F }));
		EXPECT_EQ(scene->meshes.at(0).primitives.at(0).materialSlot, noIndex);
	}

	TEST(GltfTranslator, RejectsUriOutsideSourceFolder) {
		for (const auto* uri : { "../x.bin", "a/../../x.bin", "C:/x.bin", "file:///x.bin", "/x.bin", "%2E%2E/x.bin", "..\\x.bin", "\\\\server\\x.bin", "C:x.bin" }) {
			auto escaped = String {};
			for (const auto* c = uri; *c != 0; ++c) {
				escaped += *c;
				if (*c == '\\') {
					escaped += '\\';
				}
			}
			const auto json = triangleJson(std::format(R"("uri":"{}")", escaped));
			auto set = makeSet("tri.gltf", json);
			set.bytes.emplace(path("x.bin"), triangleBytes());

			const auto scene = GltfTranslator {}.translate(set, ImportSettings {}, discard);
			ASSERT_FALSE(scene.has_value()) << uri;
			EXPECT_EQ(codeOf(scene), "IMP0008") << uri;
		}
	}

	TEST(GltfTranslator, RejectsImageUriOutsideSourceFolder) {
		const auto json = triangleJson("\"uri\":\"" + dataUri(triangleBytes()) + "\"", {}, {}, "\"count\":3", R"("uri":"../tex.png")");
		const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {}, discard);
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0008");
	}

	TEST(GltfTranslator, DracoPrimitiveFlagRefused) {
		auto json = triangleJson("\"uri\":\"" + dataUri(triangleBytes()) + "\"");
		const auto at = json.find(R"("indices":1)");
		json.insert(at, R"("extensions":{"KHR_draco_mesh_compression":{"bufferView":0,"attributes":{"POSITION":0}}},)");
		const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {}, discard);
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0007");
	}

	/** u16 indices (0 0 0), sparse index at 6, three sparse floats at 8; one position accessor, sparse only. */
	String sparseJson(const u64 count_, const u32 sparseIndex_, const u64 valuesLength_, const u64 valuesOffset_ = 0, const StringView mode_ = "4") {
		auto bin = Bytes {};
		for (const auto i : { u16 { 0 }, u16 { 0 }, u16 { 0 }, static_cast<u16>(sparseIndex_) }) {
			append(bin, i);
		}
		for (const auto v : { 5.F, 6.F, 7.F }) {
			append(bin, v);
		}
		return String {
			R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"S","mesh":0}],)"
			R"("meshes":[{"primitives":[{"attributes":{"POSITION":0},"mode":)"
		} + String { mode_ } + R"(}]}],"accessors":[{"componentType":5126,"count":)" + std::to_string(count_) +
			R"(,"type":"VEC3","sparse":{"count":1,"indices":{"bufferView":1,"componentType":5123},)"
			R"("values":{"bufferView":2,"byteOffset":)" + std::to_string(valuesOffset_) + R"(}}}],)"
			R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":6},{"buffer":0,"byteOffset":6,"byteLength":2},{"buffer":0,"byteOffset":8,"byteLength":)" +
			std::to_string(valuesLength_) + R"(}],"buffers":[{"uri":")" + dataUri(bin) + R"(","byteLength":20}]})";
	}

	TEST(GltfTranslator, PointsPrimitiveWarnsAndRestTranslates) {
		auto json = triangleJson("\"uri\":\"" + dataUri(triangleBytes()) + "\"");
		const StringView tri = R"({"attributes":{"POSITION":0},"indices":1,"material":0})";
		json.replace(json.find(tri), tri.size(), R"({"attributes":{"POSITION":0},"mode":0},)" + String { tri });
		auto sink = engine::diag::CollectingSink {};
		const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {}, sink);
		ASSERT_TRUE(scene.has_value());
		ASSERT_EQ(scene->meshes.size(), 1u);
		ASSERT_EQ(scene->meshes[0].primitives.size(), 1u);
		EXPECT_FALSE(scene->meshes[0].primitives[0].streams.empty());
		ASSERT_EQ(sink.items().size(), 1u);
		EXPECT_EQ(engine::diag::formatCode(sink.items()[0].code()->code), "IMP0003");
	}

	TEST(GltfTranslator, RejectsHugeSparseAccessor) {
		const auto scene = GltfTranslator {}.translate(makeSet("s.gltf", sparseJson(0x7FFFFFFF, 0, 12)), ImportSettings {}, discard);
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0003");
	}

	TEST(GltfTranslator, AllocationBudgetRefused) {
		// three bufferless VEC3 accessors of 2^26 (768 MiB each) pass the per-accessor cap, their sum exceeds 1 GiB;
		// the set is refused before the first allocation
		const auto scene = GltfTranslator {}.translate(
			makeSet(
				"b.gltf",
				R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"B","mesh":0}],)"
				R"("meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"COLOR_0":2}}]}],)"
				R"("accessors":[{"componentType":5126,"count":67108864,"type":"VEC3"},)"
				R"({"componentType":5126,"count":67108864,"type":"VEC3"},{"componentType":5126,"count":67108864,"type":"VEC3"}]})"
			),
			ImportSettings {}, discard
		);
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0003");
	}

	TEST(GltfTranslator, RejectsSparseValuesTooShort) {
		// the view is 12 bytes, the sparse value starts at 4 and needs 12 more; cgltf_validate catches it first
		const auto scene = GltfTranslator {}.translate(makeSet("s.gltf", sparseJson(3, 1, 12, 4)), ImportSettings {}, discard);
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0002");
	}

	TEST(GltfTranslator, RejectsSparseIndexPastCount) {
		const auto scene = GltfTranslator {}.translate(makeSet("s.gltf", sparseJson(3, 3, 12)), ImportSettings {}, discard);
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0003");
	}

	TEST(GltfTranslator, TriangleFanBecomesList) {
		// four indices 0 1 2 1: strip gives (0 1 2) (2 1 1), fan gives (0 1 2) (0 2 1)
		auto bin = triangleBytes();
		const auto one = u16 { 1 };
		std::memcpy(bin.data() + 42, &one, 2);
		auto json = triangleJson("\"uri\":\"" + dataUri(bin) + "\"");
		json.replace(json.find(R"("count":3,"type":"SCALAR")"), 25, R"("count":4,"type":"SCALAR")");
		json.replace(json.find(R"("byteLength":6})"), 15, R"("byteLength":8})");
		auto fan = json;
		fan.replace(fan.find(R"("indices":1)"), 11, R"("indices":1,"mode":6)");
		const auto fanScene = GltfTranslator {}.translate(makeSet("tri.gltf", fan), ImportSettings {}, discard);
		ASSERT_TRUE(fanScene.has_value());
		EXPECT_EQ(fanScene->meshes[0].primitives[0].indices, (Vector<u32> { 0, 1, 2, 0, 2, 1 }));

		auto strip = json;
		strip.replace(strip.find(R"("indices":1)"), 11, R"("indices":1,"mode":5)");
		const auto stripScene = GltfTranslator {}.translate(makeSet("tri.gltf", strip), ImportSettings {}, discard);
		ASSERT_TRUE(stripScene.has_value());
		EXPECT_EQ(stripScene->meshes[0].primitives[0].indices, (Vector<u32> { 0, 1, 2, 2, 1, 1 }));
	}

	TEST(GltfTranslator, RejectsAccessorPastBuffer) {
		// count 4 needs 48 bytes in a 36 byte view
		const auto json = triangleJson("\"uri\":\"" + dataUri(triangleBytes()) + "\"", {}, {}, "\"count\":4");
		const auto past = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {}, discard);
		ASSERT_FALSE(past.has_value());
		EXPECT_EQ(codeOf(past), "IMP0002"); // cgltf_validate rejects it before checkRange

		// the file holds fewer bytes than the declared byteLength
		auto set = makeSet("tri.gltf", triangleJson(R"("uri":"tri.bin")"));
		set.bytes.emplace(path("tri.bin"), toBytes("short"));
		const auto shortFile = GltfTranslator {}.translate(set, ImportSettings {}, discard);
		ASSERT_FALSE(shortFile.has_value());
		EXPECT_EQ(codeOf(shortFile), "IMP0002");
	}
	/** One plain triangle fixture whose views are replaced by meshopt views over a second, compressed buffer. */
	String meshoptJson(const u64 vertexCount_ = 3, const StringView extension_ = "EXT_meshopt_compression") {
		auto positions = triangleBytes();
		positions.resize(36);
		auto vertices = Bytes(meshopt_encodeVertexBufferBound(3, 12));
		vertices.resize(meshopt_encodeVertexBuffer(reinterpret_cast<ptr<unsigned char>>(vertices.data()), vertices.size(), positions.data(), 3, 12));

		const auto triangle = std::array<unsigned int, 3> { 0u, 1u, 2u };
		auto indices = Bytes(meshopt_encodeIndexBufferBound(3, 3));
		indices.resize(meshopt_encodeIndexBuffer(reinterpret_cast<ptr<unsigned char>>(indices.data()), indices.size(), triangle.data(), 3));

		auto packed = vertices;
		packed.insert(packed.end(), indices.begin(), indices.end());

		// buffer 0 only holds zeros: the vertices can only come from the decoder
		auto json = triangleJson("\"uri\":\"" + dataUri(Bytes(44, _::byte { 0 })) + "\"");
		const auto views = String { R"({"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6})" };
		const auto vertexView = std::format(
			R"({{"buffer":0,"byteLength":36,"extensions":{{"{}":{{"buffer":1,"byteOffset":0,"byteLength":{},"byteStride":12,"mode":"ATTRIBUTES","count":{}}}}}}})",
			extension_,
			vertices.size(),
			vertexCount_
		);
		const auto indexView = std::format(
			R"({{"buffer":0,"byteOffset":36,"byteLength":6,"extensions":{{"{}":{{"buffer":1,"byteOffset":{},"byteLength":{},"byteStride":2,"mode":"TRIANGLES","count":3}}}}}})",
			extension_,
			vertices.size(),
			indices.size()
		);
		json.replace(json.find(views), views.size(), vertexView + "," + indexView);
		const auto tail = String { R"(,"byteLength":44}])" };
		json.replace(json.find(tail), tail.size(), R"(,"byteLength":44},{"uri":")" + dataUri(packed) + R"(","byteLength":)" + std::to_string(packed.size()) + "}]");
		return json;
	}

	TEST(GltfTranslator, MeshoptDecoded) {
		const auto plain = GltfTranslator {}.translate(
			makeSet("tri.gltf", triangleJson("\"uri\":\"" + dataUri(triangleBytes()) + "\"")),
			ImportSettings {},
			discard
		);
		ASSERT_TRUE(plain.has_value());

		for (const auto* extension : { "EXT_meshopt_compression", "KHR_meshopt_compression" }) {
			const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", meshoptJson(3, extension)), ImportSettings {}, discard);
			ASSERT_TRUE(scene.has_value()) << extension;
			const auto& got = scene->meshes[0].primitives[0];
			const auto& want = plain->meshes[0].primitives[0];
			EXPECT_EQ(std::get<Vector<f32>>(got.streams.at(Attribute::ePosition).data), std::get<Vector<f32>>(want.streams.at(Attribute::ePosition).data));
			EXPECT_EQ(got.indices, want.indices);
		}
	}

	TEST(GltfTranslator, MeshoptKhrRefusals) {
		const auto vertexView = String { R"("buffer":1,"byteOffset":0,"byteLength")" };
		const auto cases = std::vector<std::pair<String, String>> {
			{ "missing buffer", [&] {
				  auto j = meshoptJson(3, "KHR_meshopt_compression");
				  j.replace(j.find(vertexView), vertexView.size(), R"("byteOffset":0,"byteLength")");
				  return j;
			  }() },
			{ "unknown filter", [&] {
				  auto j = meshoptJson(3, "KHR_meshopt_compression");
				  j.replace(j.find(R"("mode":"ATTRIBUTES")"), 19, R"("mode":"ATTRIBUTES","filter":"BOGUS")");
				  return j;
			  }() },
			{ "stride mismatch", [&] {
				  auto j = meshoptJson(3, "KHR_meshopt_compression");
				  j.replace(j.find(R"("byteLength":36,"extensions")"), 28, R"("byteLength":36,"byteStride":8,"extensions")");
				  return j;
			  }() },
			{ "size mismatch", meshoptJson(4, "KHR_meshopt_compression") },
			// 4 vertices of 12 bytes do not fill the 36 byte view
			{ "size mismatch (EXT)", meshoptJson(4) },
		};
		for (const auto& [name, json] : cases) {
			const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {}, discard);
			ASSERT_FALSE(scene.has_value()) << name;
			EXPECT_EQ(codeOf(scene), "IMP0002") << name;
		}
	}

	/** Binary layout: positions 0, indices 36, morph deltas 44, joints 80, weights 92, inverse binds 140, times 268, translations 276. */
	String skinJson() {
		auto bin = triangleBytes();
		bin.resize(44);
		for (const auto v : { 0.F, 0.F, 0.5F, 0.F, 0.F, 0.5F, 0.F, 0.F, 0.5F }) {
			append(bin, v);
		}
		for (u32 k = 0; k < 3; ++k) {
			for (const auto j : { u8 { 1 }, u8 { 0 }, u8 { 0 }, u8 { 0 } }) {
				append(bin, j);
			}
		}
		for (u32 k = 0; k < 3; ++k) {
			for (const auto w : { 1.F, 0.F, 0.F, 0.F }) {
				append(bin, w);
			}
		}
		for (const auto drop : { -1.F, -2.F }) {
			for (const auto v : { 1.F, 0.F, 0.F, 0.F, 0.F, 1.F, 0.F, 0.F, 0.F, 0.F, 1.F, 0.F, 0.F, drop, 0.F, 1.F }) {
				append(bin, v);
			}
		}
		for (const auto v : { 0.F, 1.F, 0.F, 0.F, 0.F, 3.F, 0.F, 0.F }) {
			append(bin, v);
		}
		// cubic spline: per key in-tangent, value, out-tangent
		for (const auto v : { 0.F, 0.F, 0.F, 1.F, 2.F, 3.F, 0.F, 0.F, 0.F, 0.F, 0.F, 0.F, 4.F, 5.F, 6.F, 0.F, 0.F, 0.F }) {
			append(bin, v);
		}

		auto json = String { R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],)" };
		json += R"("nodes":[{"name":"Skinned","mesh":0,"skin":0},{"name":"J0","children":[2]},{"name":"J1"}],)";
		json += R"("meshes":[{"extras":{"targetNames":["smile"]},"primitives":[{"attributes":{"POSITION":0,"JOINTS_0":3,"WEIGHTS_0":4},"indices":1,"targets":[{"POSITION":2}]}]}],)";
		json += R"("skins":[{"joints":[1,2],"inverseBindMatrices":5}],)";
		json += R"("animations":[{"name":"Move","samplers":[{"input":6,"output":7,"interpolation":"LINEAR"},{"input":6,"output":8,"interpolation":"CUBICSPLINE"}],"channels":[{"sampler":0,"target":{"node":1,"path":"translation"}},{"sampler":1,"target":{"node":2,"path":"translation"}}]}],)";
		json += R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]},)";
		json += R"({"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"},)";
		json += R"({"bufferView":2,"componentType":5126,"count":3,"type":"VEC3"},)";
		json += R"({"bufferView":3,"componentType":5121,"count":3,"type":"VEC4"},)";
		json += R"({"bufferView":4,"componentType":5126,"count":3,"type":"VEC4"},)";
		json += R"({"bufferView":5,"componentType":5126,"count":2,"type":"MAT4"},)";
		json += R"({"bufferView":6,"componentType":5126,"count":2,"type":"SCALAR","min":[0],"max":[1]},)";
		json += R"({"bufferView":7,"componentType":5126,"count":2,"type":"VEC3"},)";
		json += R"({"bufferView":8,"componentType":5126,"count":6,"type":"VEC3"}],)";
		json += R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6},{"buffer":0,"byteOffset":44,"byteLength":36},)";
		json += R"({"buffer":0,"byteOffset":80,"byteLength":12},{"buffer":0,"byteOffset":92,"byteLength":48},{"buffer":0,"byteOffset":140,"byteLength":128},)";
		json += R"({"buffer":0,"byteOffset":268,"byteLength":8},{"buffer":0,"byteOffset":276,"byteLength":24},{"buffer":0,"byteOffset":300,"byteLength":72}],)";
		json += R"("buffers":[{"uri":")" + dataUri(bin) + R"(","byteLength":372}]})";
		return json;
	}

	TEST(GltfTranslator, SkinsMorphsClipsInScene) {
		const auto scene = GltfTranslator {}.translate(makeSet("skin.gltf", skinJson()), ImportSettings {}, discard);
		ASSERT_TRUE(scene.has_value());
		ASSERT_EQ(scene->skins.size(), 1u);
		ASSERT_EQ(scene->animations.size(), 1u);
		ASSERT_EQ(scene->meshes[0].primitives.size(), 1u);
		const auto& primitive = scene->meshes[0].primitives[0];
		ASSERT_EQ(primitive.morphs.size(), 1u);
		EXPECT_EQ(primitive.morphs[0].name, "smile");
		EXPECT_EQ(
			std::get<Vector<f32>>(primitive.morphs[0].streams.at(Attribute::ePosition).data),
			(Vector<f32> { 0.F, 0.F, 0.5F, 0.F, 0.F, 0.5F, 0.F, 0.F, 0.5F })
		);

		EXPECT_EQ(scene->skins[0].joints, (Vector<u32> { 1, 2 }));
		ASSERT_EQ(scene->skins[0].inverseBind.size(), 2u);
		for (u32 m = 0; m < 2; ++m) {
			const auto& ibm = scene->skins[0].inverseBind[m];
			for (u32 c = 0; c < 4; ++c) {
				for (u32 r = 0; r < 4; ++r) {
					const auto expected = c == 3 and r == 1 ? -static_cast<f32>(m + 1) : (c == r ? 1.F : 0.F);
					EXPECT_EQ(ibm[c][r], expected) << m << " " << c << " " << r;
				}
			}
			EXPECT_EQ(ibm[3][3], 1.F);
		}
		EXPECT_EQ(scene->nodes[0].skin, 0u);

		EXPECT_EQ(std::get<Vector<u16>>(primitive.streams.at(Attribute::eJoints0).data), (Vector<u16> { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 }));
		EXPECT_EQ(
			std::get<Vector<f32>>(primitive.streams.at(Attribute::eWeights0).data),
			(Vector<f32> { 1.F, 0.F, 0.F, 0.F, 1.F, 0.F, 0.F, 0.F, 1.F, 0.F, 0.F, 0.F })
		);

		const auto& clip = scene->animations[0];
		ASSERT_EQ(clip.channels.size(), 2u);
		EXPECT_EQ(clip.channels[0].node, 1u);
		EXPECT_EQ(clip.channels[0].path, AnimationPath::eTranslation);
		EXPECT_EQ(clip.channels[0].interpolation, Interpolation::eLinear);
		EXPECT_EQ(clip.channels[0].times, (Vector<f32> { 0.F, 1.F }));
		EXPECT_EQ(clip.channels[0].values, (Vector<f32> { 0.F, 0.F, 0.F, 3.F, 0.F, 0.F }));
		EXPECT_EQ(clip.channels[1].node, 2u);
		EXPECT_EQ(clip.channels[1].interpolation, Interpolation::eCubic);
		EXPECT_EQ(clip.channels[1].times.size(), 2u);
		EXPECT_EQ(clip.channels[1].values.size(), 3u * 3u * 2u);
		EXPECT_EQ(clip.channels[1].values[3], 1.F);
		EXPECT_EQ(clip.channels[1].values[12], 4.F);
	}

	/** One buffer of `size_` bytes and one view over it, wired the way cgltf does. */
	struct RawGltf {
		cgltf_buffer buffer {};
		cgltf_buffer_view view {};
		cgltf_data data {};
		Vector<_::byte> bytes;

		explicit RawGltf(const u64 size_, const u64 viewOffset_, const u64 viewSize_) :
			bytes(size_) {
			buffer.size = size_;
			view.buffer = &buffer;
			view.offset = viewOffset_;
			view.size = viewSize_;
			data.buffers = &buffer;
			data.buffers_count = 1;
			data.buffer_views = &view;
			data.buffer_views_count = 1;
		}

		[[nodiscard]] BufferBytes spans() const {
			return BufferBytes { std::span<const _::byte> { bytes } };
		}
	};

	TEST(GltfAccessors, ViewBytesRefusesAViewPastItsBuffer) {
		const auto ok = RawGltf { 16, 4, 8 };
		const auto good = viewBytes(ok.data, ok.spans(), ok.view);
		ASSERT_TRUE(good.has_value());
		EXPECT_EQ(good->size(), 8u);
		EXPECT_EQ(good->data(), ok.bytes.data() + 4);

		const auto bad = RawGltf { 16, 12, 8 };
		const auto refused = viewBytes(bad.data, bad.spans(), bad.view);
		ASSERT_FALSE(refused.has_value());
		EXPECT_EQ(refused.error(), "buffer view runs past its buffer");
	}

	TEST(GltfAccessors, ChargeRefusesAboveTheRemainingBudget) {
		auto budget = AllocationBudget { .remaining = 10 };
		EXPECT_TRUE(budget.charge(10));
		EXPECT_EQ(budget.remaining, 0u);
		EXPECT_FALSE(budget.exceeded);

		EXPECT_FALSE(budget.charge(1));
		EXPECT_TRUE(budget.exceeded);
		EXPECT_EQ(budget.remaining, 0u);
	}

	TEST(GltfAccessors, ReadFloatsRefusesAnOverrunBudgetBeforeAllocating) {
		auto raw = RawGltf { 16, 0, 16 };
		auto accessor = cgltf_accessor {};
		accessor.component_type = cgltf_component_type_r_32f;
		accessor.type = cgltf_type_scalar;
		accessor.count = 4;
		accessor.buffer_view = &raw.view;

		auto budget = AllocationBudget { .remaining = 8 };
		const auto result = readFloats(raw.data, raw.spans(), accessor, budget);
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(result.error(), "allocation budget exceeded");
		EXPECT_TRUE(budget.exceeded);
	}

	TEST(GltfAccessors, ReadIndicesRefusesAnAccessorPastItsView) {
		auto raw = RawGltf { 16, 0, 4 };
		auto accessor = cgltf_accessor {};
		accessor.component_type = cgltf_component_type_r_16u;
		accessor.type = cgltf_type_scalar;
		accessor.count = 3;
		accessor.buffer_view = &raw.view;

		auto budget = AllocationBudget {};
		const auto result = readIndices(raw.data, raw.spans(), accessor, budget);
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(result.error(), "accessor runs past the buffer view");
	}

	TEST(GltfAccessors, DecodeMeshoptViewsChargesTheDecodedSize) {
		auto raw = RawGltf { 36, 0, 36 };
		raw.view.has_meshopt_compression = true;
		raw.view.meshopt_compression.buffer = &raw.buffer;
		raw.view.meshopt_compression.size = 36;
		raw.view.meshopt_compression.count = 3;
		raw.view.meshopt_compression.stride = 12;
		raw.view.meshopt_compression.mode = cgltf_meshopt_compression_mode_attributes;

		auto buffers = raw.spans();
		auto storage = Vector<Vector<_::byte>> {};
		auto budget = AllocationBudget { .remaining = 35 };
		EXPECT_EQ(decodeMeshoptViews(raw.data, buffers, storage, budget), "allocation budget exceeded");
		EXPECT_TRUE(budget.exceeded);
	}

	TEST(GltfAccessors, IsMeshoptViewFollowsTheCompressionFlag) {
		auto raw = RawGltf { 16, 0, 16 };
		EXPECT_FALSE(isMeshoptView(raw.view));

		raw.view.has_meshopt_compression = true;
		EXPECT_TRUE(isMeshoptView(raw.view));
	}

	TEST(GltfAccessors, IsMeshoptFallbackReadsTheFallbackFlag) {
		auto raw = RawGltf { 16, 0, 16 };
		EXPECT_FALSE(isMeshoptFallback(raw.buffer));

		auto data = String { R"({"fallback":true})" };
		auto off = String { R"({"fallback":false})" };
		auto extension = cgltf_extension { .name = const_cast<ptr<char>>("EXT_meshopt_compression"), .data = data.data() };
		raw.buffer.extensions = &extension;
		raw.buffer.extensions_count = 1;
		EXPECT_TRUE(isMeshoptFallback(raw.buffer));

		extension.name = const_cast<ptr<char>>("KHR_meshopt_compression");
		EXPECT_TRUE(isMeshoptFallback(raw.buffer));

		extension.data = off.data();
		EXPECT_FALSE(isMeshoptFallback(raw.buffer));
	}

	TEST(GltfAccessors, ReadFloatsNormalizesIntegerComponents) {
		auto raw = RawGltf { 4, 0, 4 };
		raw.bytes[1] = _::byte { 255 };
		auto accessor = cgltf_accessor {};
		accessor.component_type = cgltf_component_type_r_8u;
		accessor.type = cgltf_type_scalar;
		accessor.count = 2;
		accessor.buffer_view = &raw.view;

		auto budget = AllocationBudget {};
		accessor.normalized = true;
		const auto normalized = readFloats(raw.data, raw.spans(), accessor, budget);
		ASSERT_TRUE(normalized.has_value());
		EXPECT_EQ(normalized->size(), 2u);
		EXPECT_FLOAT_EQ((*normalized)[0], 0.F);
		EXPECT_FLOAT_EQ((*normalized)[1], 1.F);

		accessor.normalized = false;
		const auto raws = readFloats(raw.data, raw.spans(), accessor, budget);
		ASSERT_TRUE(raws.has_value());
		EXPECT_FLOAT_EQ((*raws)[1], 255.F);
	}

	TEST(GltfTranslator, MeshoptFallbackBufferIsSkipped) {
		auto json = meshoptJson();
		json.replace(json.rfind("}]"), 2, R"(},{"byteLength":4,"extensions":{"EXT_meshopt_compression":{"fallback":true}}}])");

		const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {}, discard);
		EXPECT_TRUE(scene.has_value());
	}

	TEST(GltfTranslator, MeshoptFallbackBufferBackingAPlainViewIsNotSkipped) {
		auto json = meshoptJson();
		json.replace(json.rfind("}]"), 2, R"(},{"byteLength":4,"extensions":{"EXT_meshopt_compression":{"fallback":true}}}])");
		const auto views = json.find(R"(],"buffers")");
		ASSERT_NE(views, String::npos);
		json.insert(views, R"(,{"buffer":2,"byteLength":4})");

		const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {}, discard);
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0002");
	}

	TEST(GltfTranslator, MeshoptStrideMustMatchTheAccessor) {
		auto json = meshoptJson();
		const auto accessor = String { R"("count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0])" };
		ASSERT_NE(json.find(accessor), String::npos);
		json.replace(json.find(accessor), accessor.size(), R"("count":3,"type":"VEC2")");

		const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {}, discard);
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0002");
	}

	TEST(GltfTranslator, MissingSourcesAreReported) {
		auto empty = SourceSet {};
		empty.main = path("tri.gltf");
		const auto noMain = GltfTranslator {}.translate(empty, ImportSettings {}, discard);
		ASSERT_FALSE(noMain.has_value());
		EXPECT_EQ(codeOf(noMain), "IMP0010");

		const auto noBuffer = GltfTranslator {}.translate(
			makeSet("tri.gltf", triangleJson(R"("uri":"tri.bin")")),
			ImportSettings {},
			discard
		);
		ASSERT_FALSE(noBuffer.has_value());
		EXPECT_EQ(codeOf(noBuffer), "IMP0010");
	}

	TEST(GltfTranslator, MissingSourceMessageKeepsNonAsciiName) {
		auto empty = SourceSet {};
		empty.main = fs::Path::fromUtf8(u8"\u65E5\u672C.gltf").value();
		const auto scene = GltfTranslator {}.translate(empty, ImportSettings {}, discard);
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0010");
		EXPECT_NE(scene.error().message().find("\xE6\x97\xA5\xE6\x9C\xAC.gltf"), String::npos);
	}

	TEST(GltfTranslator, NonAsciiUrisResolveToUtf8) {
		const auto json = triangleJson("\"uri\":\"\xE6\x97\xA5\xE6\x9C\xAC.bin\"", {}, {}, "\"count\":3", R"("uri":"%C3%A9.png")");
		auto set = SourceSet {};
		set.main = fs::Path::fromUtf8(u8"models/tri.gltf").value();
		set.bytes.emplace(set.main, toBytes(json));
		set.bytes.emplace(fs::Path::fromUtf8(u8"models/\u65E5\u672C.bin").value(), triangleBytes());
		set.bytes.emplace(fs::Path::fromUtf8(u8"models/\u00E9.png").value(), toBytes("png"));

		const auto scene = GltfTranslator {}.translate(set, ImportSettings {}, discard);
		ASSERT_TRUE(scene.has_value());
		ASSERT_EQ(scene->images.size(), 1u);
		EXPECT_EQ(scene->images[0].file, u8"models/\u00E9.png");
		ASSERT_EQ(scene->dependencies.size(), 2u);
		EXPECT_EQ(scene->dependencies[0].toUtf8().value(), u8"models/\u65E5\u672C.bin");
	}

	TEST(GltfTranslator, TexCoordNamesAnExistingSet) {
		auto json = triangleJson("\"uri\":\"" + dataUri(triangleBytes()) + "\"");
		const auto scalar = String { R"("type":"SCALAR"})" };
		json.replace(json.find(scalar), scalar.size(), R"("type":"SCALAR"},{"bufferView":0,"componentType":5126,"count":3,"type":"VEC2"})");
		json.replace(json.find(R"("POSITION":0)"), 12, R"("POSITION":0,"TEXCOORD_0":2)");

		const auto fits = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {}, discard);
		EXPECT_TRUE(fits.has_value());

		json.replace(json.find(R"("baseColorTexture":{"index":0})"), 30, R"("baseColorTexture":{"index":0,"texCoord":1})");
		const auto beyond = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {}, discard);
		ASSERT_FALSE(beyond.has_value());
		// cgltf validation rejects it first (IMP0002); texCoordsFit in buildMesh backs it up (IMP0003)
		EXPECT_TRUE(codeOf(beyond) == "IMP0002" or codeOf(beyond) == "IMP0003");
	}

	TEST(GltfTranslator, TexCoordMayNameALoneHigherSet) {
		auto json = triangleJson("\"uri\":\"" + dataUri(triangleBytes()) + "\"");
		const auto scalar = String { R"("type":"SCALAR"})" };
		json.replace(json.find(scalar), scalar.size(), R"("type":"SCALAR"},{"bufferView":0,"componentType":5126,"count":3,"type":"VEC2"})");
		json.replace(json.find(R"("POSITION":0)"), 12, R"("POSITION":0,"TEXCOORD_1":2)");
		json.replace(json.find(R"("baseColorTexture":{"index":0})"), 30, R"("baseColorTexture":{"index":0,"texCoord":1})");

		const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {}, discard);
		EXPECT_TRUE(scene.has_value());
	}

	TEST(GltfTranslator, SkinRefusals) {
		const auto skin = [] { return skinJson(); };
		const auto replaced = [&](const StringView from_, const StringView to_) {
			auto json = skin();
			const auto at = json.find(from_);
			EXPECT_NE(at, String::npos) << from_;
			json.replace(at, from_.size(), to_);
			return GltfTranslator {}.translate(makeSet("skin.gltf", json), ImportSettings {}, discard);
		};

		const auto normalizedJoints = replaced(R"("bufferView":3,"componentType":5121,"count":3)", R"("bufferView":3,"componentType":5121,"normalized":true,"count":3)");
		ASSERT_FALSE(normalizedJoints.has_value());
		EXPECT_EQ(codeOf(normalizedJoints), "IMP0003");

		const auto fewMatrices = replaced(R"("bufferView":5,"componentType":5126,"count":2)", R"("bufferView":5,"componentType":5126,"count":1)");
		ASSERT_FALSE(fewMatrices.has_value());
		EXPECT_NE(codeOf(fewMatrices), "");

		const auto vectorInput = replaced(R"("input":6,"output":7)", R"("input":7,"output":7)");
		ASSERT_FALSE(vectorInput.has_value());
		EXPECT_NE(codeOf(vectorInput), "");
	}

	TEST(GltfTranslator, SkinWithoutInverseBindsDefaultsToIdentity) {
		auto json = skinJson();
		const auto member = String { R"(,"inverseBindMatrices":5)" };
		json.replace(json.find(member), member.size(), "");

		const auto scene = GltfTranslator {}.translate(makeSet("skin.gltf", json), ImportSettings {}, discard);
		ASSERT_TRUE(scene.has_value());
		ASSERT_EQ(scene->skins.size(), 1u);
		ASSERT_EQ(scene->skins[0].inverseBind.size(), 2u);
		for (const auto& matrix : scene->skins[0].inverseBind) {
			for (u32 c = 0; c < 4; ++c) {
				for (u32 r = 0; r < 4; ++r) {
					EXPECT_EQ(matrix[c][r], c == r ? 1.F : 0.F);
				}
			}
		}
	}
}
