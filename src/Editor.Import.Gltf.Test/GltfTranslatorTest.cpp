#include "pch.h"

/**/

import Editor.Import;
import Editor.Import.Gltf;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Filesystem;
import std;

using namespace hg::editor::import;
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
		const auto* at = reinterpret_cast<const _::byte*>(&value_);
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

	fs::Path path(const char* text_) {
		return fs::Path { std::filesystem::path { text_ } };
	}

	SourceSet makeSet(const char* main_, ref<const String> json_) {
		auto set = SourceSet {};
		set.main = path(main_);
		set.bytes.emplace(path(main_), toBytes(json_));
		return set;
	}

	String codeOf(ref<const Result<NeutralScene, engine::diag::Diagnostic>> result_) {
		return engine::diag::formatCode(result_.error().code()->code);
	}

	TEST(GltfTranslator, TriangleMetresYUp) {
		const auto json = triangleJson("\"uri\":\"" + dataUri(triangleBytes()) + "\"");
		const auto set = makeSet("tri.gltf", json);

		const auto scene = GltfTranslator {}.translate(set, ImportSettings {});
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

		const auto scene = GltfTranslator {}.translate(set, ImportSettings {});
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

		const auto scene = GltfTranslator {}.translate(set, ImportSettings {});
		ASSERT_TRUE(scene.has_value());
		ASSERT_EQ(scene->dependencies.size(), 2u);
		for (u64 i = 0; i < 2; ++i) {
			EXPECT_EQ(std::filesystem::path { scene->dependencies[i].native() }.lexically_normal(), expected[i].lexically_normal());
		}
		EXPECT_EQ(scene->images[0].file, "models/tex a.png");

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
		const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {});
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

		const auto scene = GltfTranslator {}.translate(makeSet("s.gltf", json), ImportSettings {});
		ASSERT_TRUE(scene.has_value());
		const auto& positions = scene->meshes.at(0).primitives.at(0).streams.at(Attribute::ePosition);
		EXPECT_EQ(std::get<Vector<f32>>(positions.data), (Vector<f32> { 0.F, 0.F, 0.F, 0.F, 0.F, 0.F, 5.F, 6.F, 7.F }));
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

			const auto scene = GltfTranslator {}.translate(set, ImportSettings {});
			ASSERT_FALSE(scene.has_value()) << uri;
			EXPECT_EQ(codeOf(scene), "IMP0008") << uri;
		}
	}

	TEST(GltfTranslator, RejectsImageUriOutsideSourceFolder) {
		const auto json = triangleJson("\"uri\":\"" + dataUri(triangleBytes()) + "\"", {}, {}, "\"count\":3", R"("uri":"../tex.png")");
		const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {});
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0008");
	}

	TEST(GltfTranslator, DracoPrimitiveFlagRefused) {
		auto json = triangleJson("\"uri\":\"" + dataUri(triangleBytes()) + "\"");
		const auto at = json.find(R"("indices":1)");
		json.insert(at, R"("extensions":{"KHR_draco_mesh_compression":{"bufferView":0,"attributes":{"POSITION":0}}},)");
		const auto scene = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {});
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

	TEST(GltfTranslator, RejectsHugeSparseAccessor) {
		const auto scene = GltfTranslator {}.translate(makeSet("s.gltf", sparseJson(0x7FFFFFFF, 0, 12)), ImportSettings {});
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0003");
	}

	TEST(GltfTranslator, RejectsSparseValuesTooShort) {
		// the view is 12 bytes, the sparse value starts at 4 and needs 12 more; cgltf_validate catches it first
		const auto scene = GltfTranslator {}.translate(makeSet("s.gltf", sparseJson(3, 1, 12, 4)), ImportSettings {});
		ASSERT_FALSE(scene.has_value());
		EXPECT_EQ(codeOf(scene), "IMP0002");
	}

	TEST(GltfTranslator, RejectsSparseIndexPastCount) {
		const auto scene = GltfTranslator {}.translate(makeSet("s.gltf", sparseJson(3, 3, 12)), ImportSettings {});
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
		const auto fanScene = GltfTranslator {}.translate(makeSet("tri.gltf", fan), ImportSettings {});
		ASSERT_TRUE(fanScene.has_value());
		EXPECT_EQ(fanScene->meshes[0].primitives[0].indices, (Vector<u32> { 0, 1, 2, 0, 2, 1 }));

		auto strip = json;
		strip.replace(strip.find(R"("indices":1)"), 11, R"("indices":1,"mode":5)");
		const auto stripScene = GltfTranslator {}.translate(makeSet("tri.gltf", strip), ImportSettings {});
		ASSERT_TRUE(stripScene.has_value());
		EXPECT_EQ(stripScene->meshes[0].primitives[0].indices, (Vector<u32> { 0, 1, 2, 2, 1, 1 }));
	}

	TEST(GltfTranslator, RejectsAccessorPastBuffer) {
		// count 4 needs 48 bytes in a 36 byte view
		const auto json = triangleJson("\"uri\":\"" + dataUri(triangleBytes()) + "\"", {}, {}, "\"count\":4");
		const auto past = GltfTranslator {}.translate(makeSet("tri.gltf", json), ImportSettings {});
		ASSERT_FALSE(past.has_value());
		EXPECT_EQ(codeOf(past), "IMP0002"); // cgltf_validate rejects it before checkRange

		// the file holds fewer bytes than the declared byteLength
		auto set = makeSet("tri.gltf", triangleJson(R"("uri":"tri.bin")"));
		set.bytes.emplace(path("tri.bin"), toBytes("short"));
		const auto shortFile = GltfTranslator {}.translate(set, ImportSettings {});
		ASSERT_FALSE(shortFile.has_value());
		EXPECT_EQ(codeOf(shortFile), "IMP0002");
	}
}
