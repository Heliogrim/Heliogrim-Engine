#include "pch.h"

/**/

import Editor.Import;
import Engine.Assets;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace ImportValidate {
	namespace {
		Mesh::Primitive triangle() {
			auto p = Mesh::Primitive {};
			p.streams[Attribute::ePosition] = Stream { 3, Vector<f32> { 0, 0, 0, 1, 0, 0, 0, 1, 0 } };
			p.indices = { 0, 1, 2 };
			p.materialSlot = 0;
			return p;
		}

		Mesh meshOf(const String name_, const Mesh::Primitive p_) {
			auto m = Mesh { .name = name_ };
			m.primitives.push_back(p_);
			return m;
		}

		struct Outcome {
			NeutralScene scene;
			engine::diag::Diagnostics diagnostics;
		};

		Outcome validate(
			NeutralScene scene_,
			Opt<AssetGuid> defaultMaterial_ = None,
			ptr<const DenseMap<PartKey, DenseMap<String, Override>>> overrides_ = nullptr
		) {
			auto pipeline = ImportPipeline {};
			pipeline.add(makeValidateStep());
			auto sink = engine::diag::CollectingSink {};
			const auto result = pipeline.run(scene_, ImportSettings {}, "a/b.gltf", defaultMaterial_, sink, overrides_);
			EXPECT_TRUE(result.has_value());
			return Outcome { std::move(scene_), sink.take() };
		}

		String codeOf(ref<const engine::diag::Diagnostic> d_) {
			return engine::diag::formatCode(d_.code()->code);
		}

		void expectRejected(NeutralScene scene_) {
			const auto key = makePartKeys(PartKind::eMesh, scene_, std::vector<u32>(scene_.meshes.size(), noIndex)).front();
			auto out = validate(std::move(scene_));
			EXPECT_TRUE(out.scene.meshes.empty());
			ASSERT_EQ(out.diagnostics.size(), 1uz);
			EXPECT_EQ(codeOf(out.diagnostics.front()), "IMP0003");
			EXPECT_NE(out.diagnostics.front().message().find(key), String::npos);
		}
	}

	TEST(Validate, IndexOutOfRangeRejected) {
		auto p = triangle();
		p.indices = { 0, 1, 3 };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("m", std::move(p)));
		expectRejected(std::move(s));
	}

	TEST(Validate, NanPositionRejected) {
		auto p = triangle();
		std::get<Vector<f32>>(p.streams[Attribute::ePosition].data)[1] = std::numeric_limits<f32>::quiet_NaN();
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("m", std::move(p)));
		expectRejected(std::move(s));
	}

	TEST(Validate, StreamLengthMismatchRejected) {
		auto p = triangle();
		p.streams[Attribute::eNormal] = Stream { 3, Vector<f32> { 0, 0, 1, 0, 0, 1 } };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("m", std::move(p)));
		expectRejected(std::move(s));
	}

	TEST(Validate, TriangleListNotMultipleOfThreeRejected) {
		auto p = triangle();
		p.indices = { 0, 1, 2, 0 };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("m", std::move(p)));
		expectRejected(std::move(s));
	}

	TEST(Validate, JointOutOfRangeRejected) {
		auto p = triangle();
		p.streams[Attribute::eJoints0] = Stream { 4, Vector<u16> { 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0 } };
		p.streams[Attribute::eWeights0] = Stream { 4, Vector<f32> { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 } };
		auto s = NeutralScene {};
		s.nodes.push_back(Node { .name = "n", .mesh = 0, .skin = 0 });
		s.nodes.push_back(Node { .name = "j" });
		s.skins.push_back(Skin { .name = "s", .joints = { 1 } });
		s.meshes.push_back(meshOf("m", std::move(p)));
		auto out = validate(std::move(s));
		EXPECT_TRUE(out.scene.meshes.empty());
		ASSERT_EQ(out.diagnostics.size(), 1uz);
		EXPECT_EQ(codeOf(out.diagnostics.front()), "IMP0003");
	}

	TEST(Validate, WeightsRenormalised) {
		auto p = triangle();
		p.streams[Attribute::eJoints0] = Stream { 4, Vector<u16>(12, 0) };
		p.streams[Attribute::eWeights0] = Stream { 4, Vector<f32> { 0.5F, 0.4F, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 } };
		auto s = NeutralScene {};
		s.nodes.push_back(Node { .name = "n", .mesh = 0, .skin = 0 });
		s.nodes.push_back(Node { .name = "j" });
		s.skins.push_back(Skin { .name = "s", .joints = { 1 } });
		s.meshes.push_back(meshOf("m", std::move(p)));
		auto out = validate(std::move(s));
		ASSERT_EQ(out.scene.meshes.size(), 1uz);
		const auto& w = std::get<Vector<f32>>(out.scene.meshes[0].primitives[0].streams.at(Attribute::eWeights0).data);
		EXPECT_NEAR(w[0], 0.5556F, 1e-4F);
		EXPECT_NEAR(w[1], 0.4444F, 1e-4F);
		ASSERT_EQ(out.diagnostics.size(), 1uz);
		EXPECT_EQ(codeOf(out.diagnostics.front()), "IMP0009");
	}

	TEST(Validate, BadPartRejectedOthersKept) {
		auto nan = triangle();
		std::get<Vector<f32>>(nan.streams[Attribute::ePosition].data)[0] = std::numeric_limits<f32>::infinity();
		auto s = NeutralScene {};
		s.meshes.push_back(Mesh { .name = "A" });
		s.meshes.push_back(meshOf("B", std::move(nan)));
		s.meshes.push_back(meshOf("C", triangle()));
		s.nodes.push_back(Node { .name = "nc", .mesh = 2 });
		auto out = validate(std::move(s));
		ASSERT_EQ(out.scene.meshes.size(), 1uz);
		EXPECT_EQ(out.scene.meshes[0].name, "C");
		EXPECT_EQ(out.scene.nodes[0].mesh, 0u);
		EXPECT_EQ(out.diagnostics.size(), 2uz);
	}

	TEST(Validate, CubeNeedsSixSquareFaces) {
		auto s = NeutralScene {};
		s.images.push_back(Image { .name = "sky", .usage = ImageUsage::eCube, .faces = Vector<ImageFace>(5, ImageFace { 4, 4 }) });
		auto out = validate(std::move(s));
		EXPECT_TRUE(out.scene.images.empty());
		ASSERT_EQ(out.diagnostics.size(), 1uz);
		EXPECT_EQ(codeOf(out.diagnostics.front()), "IMP0003");
	}

	namespace {
		/** Triangle with joints (all 0) and the given weight sets, `w0`/`w1` per vertex of 4 each. */
		Mesh::Primitive skinned(Vector<f32> w0_, std::optional<Vector<f32>> w1_ = std::nullopt) {
			auto p = triangle();
			p.streams[Attribute::eJoints0] = Stream { 4, Vector<u16>(12, 0) };
			p.streams[Attribute::eWeights0] = Stream { 4, std::move(w0_) };
			if (w1_) {
				p.streams[Attribute::eJoints1] = Stream { 4, Vector<u16>(12, 0) };
				p.streams[Attribute::eWeights1] = Stream { 4, std::move(*w1_) };
			}
			return p;
		}

		NeutralScene skinnedScene(const Mesh::Primitive p_) {
			auto s = NeutralScene {};
			s.nodes.push_back(Node { .name = "n", .mesh = 0, .skin = 0 });
			s.nodes.push_back(Node { .name = "j" });
			s.skins.push_back(Skin { .name = "s", .joints = { 1 } });
			s.meshes.push_back(meshOf("m", p_));
			return s;
		}
	}

	TEST(Validate, EightInfluenceWeightsKeptUntouched) {
		const auto a = Vector<f32> { .7F, 0, 0, 0, .7F, 0, 0, 0, .7F, 0, 0, 0 };
		const auto b = Vector<f32> { .3F, 0, 0, 0, .3F, 0, 0, 0, .3F, 0, 0, 0 };
		auto out = validate(skinnedScene(skinned(a, b)));
		ASSERT_EQ(out.scene.meshes.size(), 1uz);
		EXPECT_TRUE(out.diagnostics.empty());
		EXPECT_EQ(std::get<Vector<f32>>(out.scene.meshes[0].primitives[0].streams.at(Attribute::eWeights0).data), a);
	}

	TEST(Validate, ZeroSecondWeightSetKept) {
		const auto a = Vector<f32> { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
		auto out = validate(skinnedScene(skinned(a, Vector<f32>(12, 0.F))));
		EXPECT_EQ(out.scene.meshes.size(), 1uz);
		EXPECT_TRUE(out.diagnostics.empty());
	}

	TEST(Validate, NonFiniteWeightRejected) {
		auto w = Vector<f32> { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
		w[1] = std::numeric_limits<f32>::infinity();
		auto out = validate(skinnedScene(skinned(std::move(w))));
		EXPECT_TRUE(out.scene.meshes.empty());
	}

	TEST(Validate, UnusedMeshWithJointsKept) {
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("m", skinned(Vector<f32> { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 })));
		auto out = validate(std::move(s));
		EXPECT_EQ(out.scene.meshes.size(), 1uz);
	}

	TEST(Validate, SharedMeshUsesSmallestSkin) {
		auto p = skinned(Vector<f32> { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 });
		std::get<Vector<u16>>(p.streams[Attribute::eJoints0].data)[0] = 3;
		auto s = NeutralScene {};
		s.nodes.push_back(Node { .name = "a", .mesh = 0, .skin = 0 });
		s.nodes.push_back(Node { .name = "b", .mesh = 0, .skin = 1 });
		s.skins.push_back(Skin { .name = "big", .joints = { 0, 0, 0, 0 } });
		s.skins.push_back(Skin { .name = "small", .joints = { 0, 0 } });
		s.meshes.push_back(meshOf("m", std::move(p)));
		auto out = validate(std::move(s));
		EXPECT_TRUE(out.scene.meshes.empty());
	}

	TEST(Validate, MorphStreamLengthMismatchRejected) {
		auto p = triangle();
		p.morphs.push_back(MorphTarget { .name = "t" });
		p.morphs[0].streams[Attribute::ePosition] = Stream { 3, Vector<f32> { 0, 0, 0 } };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("m", std::move(p)));
		expectRejected(std::move(s));
	}

	TEST(Validate, MorphNonFiniteRejected) {
		auto p = triangle();
		p.morphs.push_back(MorphTarget { .name = "t" });
		p.morphs[0].streams[Attribute::ePosition] =
			Stream { 3, Vector<f32> { 0, 0, 0, 0, 0, std::numeric_limits<f32>::quiet_NaN(), 0, 0, 0 } };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("m", std::move(p)));
		expectRejected(std::move(s));
	}

	TEST(Validate, WrongTypedPositionRejectedWithoutThrow) {
		auto p = triangle();
		p.streams[Attribute::ePosition] = Stream { 3, Vector<u16>(9, 0) };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("m", std::move(p)));
		expectRejected(std::move(s));
	}

	TEST(Validate, RejectedImageRemapsMaterialTextures) {
		auto s = NeutralScene {};
		s.images.push_back(Image { .name = "sky", .usage = ImageUsage::eCube, .faces = Vector<ImageFace>(5, ImageFace { 4, 4 }) });
		s.images.push_back(Image { .name = "ok" });
		auto m = Material { .name = "mat" };
		m.textures["a"] = TextureSlot { .image = 0 };
		m.textures["b"] = TextureSlot { .image = 1 };
		m.textures["c"] = TextureSlot { .image = 9 };
		s.materials.push_back(std::move(m));
		auto out = validate(std::move(s));
		ASSERT_EQ(out.scene.images.size(), 1uz);
		const auto& t = out.scene.materials[0].textures;
		EXPECT_EQ(t.at("a").image, noIndex);
		EXPECT_EQ(t.at("b").image, 0u);
		EXPECT_EQ(t.at("c").image, noIndex);
	}

	TEST(Validate, PipelineFillsStoredKeys) {
		auto s = NeutralScene {};
		s.nodes.push_back(Node { .name = "Triangle", .mesh = 0 });
		s.meshes.push_back(meshOf("m", triangle()));
		auto out = validate(std::move(s));
		EXPECT_EQ(out.scene.meshes[0].key, "mesh:/Triangle");
	}

	namespace {
		NeutralScene twoMeshesOneUnassigned() {
			auto bare = triangle();
			bare.materialSlot = noIndex;
			auto s = NeutralScene {};
			s.nodes.push_back(Node { .name = "Bare", .mesh = 0 });
			s.nodes.push_back(Node { .name = "Fine", .mesh = 1 });
			auto m = meshOf("m", bare);
			m.primitives.push_back(bare);
			s.meshes.push_back(std::move(m));
			s.meshes.push_back(meshOf("n", triangle()));
			return s;
		}
	}

	TEST(Validate, MissingMaterialWarnsOncePerMeshWithFix) {
		const auto guid = AssetGuid { 1u, 2u, 3u, 4u };
		auto out = validate(twoMeshesOneUnassigned(), guid);
		ASSERT_EQ(out.scene.meshes.size(), 2uz);
		ASSERT_EQ(out.diagnostics.size(), 1uz);
		const auto& d = out.diagnostics.front();
		EXPECT_EQ(codeOf(d), "IMP0015");
		const auto* at = std::get_if<engine::diag::AssetPath>(&d.primary());
		ASSERT_NE(at, nullptr);
		EXPECT_EQ(at->url, "a/b.gltf");
		EXPECT_EQ(at->recordPath, "overrides/mesh:/Bare/material");
		ASSERT_EQ(d.fixes().size(), 1uz);
		const auto& fix = d.fixes().front();
		EXPECT_EQ(fix.title, "assign the default material");
		EXPECT_TRUE(fix.edits.empty());
		EXPECT_EQ(fix.applicability, engine::diag::Applicability::eMachineApplicable);
		ASSERT_EQ(fix.recordEdits.size(), 1uz);
		EXPECT_EQ(fix.recordEdits[0].at.recordPath, at->recordPath);
		EXPECT_EQ(fix.recordEdits[0].value, encodeGuid4228(guid));
		// golden: pinned text of the rendered diagnostic
		EXPECT_EQ(
			engine::diag::render(d),
			"warning[IMP0015]: mesh:/Bare: a primitive names no material\n"
			"  --> asset a/b.gltf#overrides/mesh:/Bare/material\n"
			"  = help: assign the default material\n"
		);
	}

	TEST(Validate, MissingMaterialWithoutDefaultCarriesNoFix) {
		auto out = validate(twoMeshesOneUnassigned());
		ASSERT_EQ(out.diagnostics.size(), 1uz);
		EXPECT_EQ(codeOf(out.diagnostics.front()), "IMP0015");
		EXPECT_TRUE(out.diagnostics.front().fixes().empty());
	}

	TEST(Validate, MissingMaterialSilentWithExistingOverride) {
		auto overrides = DenseMap<PartKey, DenseMap<String, Override>> {};
		overrides["mesh:/Bare"].insert_or_assign("material", Override { AssetGuid { 1u, 2u, 3u, 4u } });
		auto out = validate(twoMeshesOneUnassigned(), AssetGuid { 1u, 2u, 3u, 4u }, &overrides);
		EXPECT_TRUE(out.diagnostics.empty());
	}

	TEST(Validate, RejectedMeshWithUnassignedPrimitiveSkipsMissingMaterial) {
		auto bare = triangle();
		bare.materialSlot = noIndex;
		auto bad = bare;
		bad.indices = { 0, 1, 3 };
		auto m = meshOf("m", bare);
		m.primitives.push_back(std::move(bad));
		auto s = NeutralScene {};
		s.meshes.push_back(std::move(m));
		auto out = validate(std::move(s), AssetGuid { 1u, 2u, 3u, 4u });
		ASSERT_EQ(out.diagnostics.size(), 1uz);
		EXPECT_EQ(codeOf(out.diagnostics.front()), "IMP0003");
	}
}
