#include "pch.h"

/**/

import Editor.Import;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace ImportGeometry {
	namespace {
		Mesh::Primitive triangleAt(const f32 x_, const f32 y_, const f32 z_) {
			auto p = Mesh::Primitive {};
			p.streams[Attribute::ePosition] = Stream { 3, Vector<f32> { x_, y_, z_, x_ + 1, y_, z_, x_, y_ + 1, z_ } };
			p.indices = { 0, 1, 2 };
			return p;
		}

		Mesh meshOf(String name_, Mesh::Primitive p_) {
			auto m = Mesh { .name = std::move(name_) };
			m.primitives.push_back(std::move(p_));
			return m;
		}

		const Vector<f32>& positions(ref<const Mesh::Primitive> p_) {
			return std::get<Vector<f32>>(p_.streams.at(Attribute::ePosition).data);
		}

		engine::diag::Diagnostics run(ImportStep step_, ref<NeutralScene> scene_, ref<const ImportSettings> settings_) {
			auto pipeline = ImportPipeline {};
			pipeline.add(std::move(step_));
			auto sink = engine::diag::CollectingSink {};
			EXPECT_TRUE(pipeline.run(scene_, settings_, sink).has_value());
			return sink.take();
		}

		ImportSettings with(const StringView id_, SettingValue value_) {
			auto s = ImportSettings {};
			s.values.insert_or_assign(String { id_ }, std::move(value_));
			return s;
		}
	}

	TEST(ConvertSpace, ZUpToYUp) {
		auto s = NeutralScene {};
		auto p = Mesh::Primitive {};
		p.streams[Attribute::ePosition] = Stream { 3, Vector<f32> { 0, 0, 1, 0, 0, 2, 0, 1, 1 } };
		p.indices = { 0, 1, 2 };
		s.meshes.push_back(meshOf("m", std::move(p)));
		run(makeConvertSpaceStep(), s, with("upAxis", SettingValue { String { "+Z" } }));

		const auto& v = positions(s.meshes[0].primitives[0]);
		EXPECT_NEAR(v[0], 0.F, 1e-6);
		EXPECT_NEAR(v[1], 1.F, 1e-6);
		EXPECT_NEAR(v[2], 0.F, 1e-6);
		EXPECT_NEAR(v[4], 2.F, 1e-6);
		EXPECT_NEAR(v[8], -1.F, 1e-6);
	}

	TEST(ConvertSpace, UnitScaleScalesPositionsOnly) {
		auto s = NeutralScene {};
		auto p = triangleAt(100, 0, 0);
		p.streams[Attribute::eNormal] = Stream { 3, Vector<f32> { 0, 0, 1, 0, 0, 1, 0, 0, 1 } };
		s.meshes.push_back(meshOf("m", std::move(p)));
		run(makeConvertSpaceStep(), s, with("unitScale", SettingValue { 0.01 }));

		const auto& prim = s.meshes[0].primitives[0];
		EXPECT_NEAR(positions(prim)[0], 1.F, 1e-5);
		EXPECT_NEAR(std::get<Vector<f32>>(prim.streams.at(Attribute::eNormal).data)[2], 1.F, 1e-6);
	}

	TEST(FoldParts, UcxAndLod) {
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("Rock", triangleAt(0, 0, 0)));
		s.meshes.push_back(meshOf("UCX_Rock_01", triangleAt(0, 0, 0)));
		s.meshes.push_back(meshOf("Rock_LOD1", triangleAt(0, 0, 0)));
		s.nodes.push_back(Node { .name = "n2", .mesh = 2 });
		run(makeFoldPartsStep(), s, ImportSettings {});

		ASSERT_EQ(s.meshes.size(), 1uz);
		EXPECT_EQ(s.meshes[0].name, "Rock");
		EXPECT_EQ(s.meshes[0].collision.size(), 1uz);
		EXPECT_TRUE(s.meshes[0].lods.contains(1u));
		EXPECT_EQ(s.nodes[0].mesh, noIndex);
	}

	TEST(FoldParts, DuplicateLodLevelRejectsTheSecond) {
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("Rock", triangleAt(0, 0, 0)));
		s.meshes.push_back(meshOf("Rock_LOD1", triangleAt(0, 0, 0)));
		s.meshes.push_back(meshOf("Rock_LOD01", triangleAt(5, 0, 0)));
		const auto diagnostics = run(makeFoldPartsStep(), s, ImportSettings {});

		ASSERT_EQ(s.meshes.size(), 1uz);
		ASSERT_EQ(s.meshes[0].lods.size(), 1uz);
		EXPECT_EQ(positions(s.meshes[0].lods.at(1u)[0])[0], 0.F);
		ASSERT_EQ(diagnostics.size(), 1uz);
		EXPECT_EQ(engine::diag::formatCode(diagnostics.front().code()->code), "IMP0003");
	}

	TEST(PartsMode, MergeBakesTransforms) {
		auto s = NeutralScene {};
		auto a = triangleAt(0, 0, 0);
		a.materialSlot = 0;
		auto b = triangleAt(0, 0, 0);
		b.materialSlot = 1;
		s.meshes.push_back(meshOf("A", std::move(a)));
		s.meshes.push_back(meshOf("B", std::move(b)));
		s.nodes.push_back(Node { .name = "na", .translation = { 1.F, 0.F, 0.F }, .mesh = 0 });
		s.nodes.push_back(Node { .name = "nb", .translation = { -1.F, 0.F, 0.F }, .mesh = 1 });
		run(makePartsModeStep(), s, with("partsMode", SettingValue { String { "merge" } }));

		ASSERT_EQ(s.meshes.size(), 1uz);
		ASSERT_EQ(s.meshes[0].primitives.size(), 2uz);
		EXPECT_EQ(s.meshes[0].primitives[0].materialSlot, 0u);
		EXPECT_EQ(s.meshes[0].primitives[1].materialSlot, 1u);
		EXPECT_NEAR(positions(s.meshes[0].primitives[0])[0], 1.F, 1e-6);
		EXPECT_NEAR(positions(s.meshes[0].primitives[1])[0], -1.F, 1e-6);
		auto carriers = 0;
		for (const auto& n : s.nodes) {
			carriers += n.mesh == 0u ? 1 : 0;
		}
		EXPECT_EQ(carriers, 1);
		EXPECT_EQ(s.meshes[0].key, "mesh:/#merged");
	}

	TEST(PartsMode, MirroredBakeFlipsTangentW) {
		auto s = NeutralScene {};
		auto p = triangleAt(0, 0, 0);
		p.streams[Attribute::eTangent] = Stream { 4, Vector<f32> { 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, -1 } };
		s.meshes.push_back(meshOf("A", std::move(p)));
		s.nodes.push_back(Node { .name = "n", .scale = { -1.F, 1.F, 1.F }, .mesh = 0 });
		run(makePartsModeStep(), s, with("partsMode", SettingValue { String { "merge" } }));

		ASSERT_EQ(s.meshes.size(), 1uz);
		const auto& t = std::get<Vector<f32>>(s.meshes[0].primitives[0].streams.at(Attribute::eTangent).data);
		EXPECT_EQ(t[3], -1.F);
		EXPECT_EQ(t[7], -1.F);
		EXPECT_EQ(t[11], 1.F);
		EXPECT_EQ(s.meshes[0].primitives[0].indices, (Vector<u32> { 0, 2, 1 }));
	}

	TEST(PartsMode, MirroredBakeFlipsUnindexedWinding) {
		auto s = NeutralScene {};
		auto p = triangleAt(0, 0, 0);
		p.indices.clear();
		s.meshes.push_back(meshOf("A", std::move(p)));
		s.nodes.push_back(Node { .name = "n", .scale = { -1.F, 1.F, 1.F }, .mesh = 0 });
		run(makePartsModeStep(), s, with("partsMode", SettingValue { String { "merge" } }));

		ASSERT_EQ(s.meshes.size(), 1uz);
		EXPECT_EQ(s.meshes[0].primitives[0].indices, (Vector<u32> { 0, 2, 1 }));
	}

	TEST(PartsMode, FoldedCollisionSurvivesMerge) {
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("Rock", triangleAt(0, 0, 0)));
		s.meshes.push_back(meshOf("UCX_Rock_01", triangleAt(0, 0, 0)));
		s.nodes.push_back(Node { .name = "n", .translation = { 2.F, 0.F, 0.F }, .mesh = 0 });
		auto pipeline = ImportPipeline {};
		pipeline.add(makeFoldPartsStep());
		pipeline.add(makePartsModeStep());
		auto sink = engine::diag::CollectingSink {};
		ASSERT_TRUE(pipeline.run(s, with("partsMode", SettingValue { String { "merge" } }), sink).has_value());

		ASSERT_EQ(s.meshes.size(), 1uz);
		ASSERT_EQ(s.meshes[0].collision.size(), 1uz);
		EXPECT_NEAR(positions(s.meshes[0].collision[0][0])[0], 2.F, 1e-6);
	}

	TEST(PartsMode, ByHierarchyKeysStayDistinctForEqualRootNames) {
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("A", triangleAt(0, 0, 0)));
		s.meshes.push_back(meshOf("B", triangleAt(0, 0, 0)));
		s.nodes.push_back(Node { .name = "R" });
		s.nodes.push_back(Node { .name = "c", .parent = 0, .mesh = 0 });
		s.nodes.push_back(Node { .name = "R" });
		s.nodes.push_back(Node { .name = "c", .parent = 2, .mesh = 1 });
		run(makePartsModeStep(), s, with("partsMode", SettingValue { String { "byHierarchy" } }));

		ASSERT_EQ(s.meshes.size(), 2uz);
		EXPECT_NE(s.meshes[0].key, s.meshes[1].key);
		EXPECT_EQ(s.meshes[0].primitives.size(), 1uz);
		EXPECT_EQ(s.meshes[1].primitives.size(), 1uz);
		EXPECT_TRUE(s.meshes[0].key.ends_with("/#merged"));
	}

	TEST(PartsMode, UnreferencedMeshIsKept) {
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("Used", triangleAt(0, 0, 0)));
		s.meshes.push_back(meshOf("Orphan", triangleAt(5, 0, 0)));
		s.nodes.push_back(Node { .name = "n", .mesh = 0 });
		run(makePartsModeStep(), s, with("partsMode", SettingValue { String { "merge" } }));

		ASSERT_EQ(s.meshes.size(), 2uz);
		EXPECT_EQ(s.meshes[1].name, "Orphan");
		EXPECT_NEAR(positions(s.meshes[1].primitives[0])[0], 5.F, 1e-6);
	}

	TEST(Triangulate, QuadAndNgon) {
		auto s = NeutralScene {};
		auto quad = Mesh::Primitive {};
		quad.streams[Attribute::ePosition] = Stream { 3, Vector<f32> { 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0 } };
		quad.indices = { 0, 1, 2, 3 };
		quad.faceSizes = { 4 };
		auto penta = Mesh::Primitive {};
		penta.streams[Attribute::ePosition] = Stream { 3, Vector<f32> { 0, 0, 0, 1, 0, 0, 2, 1, 0, 1, 2, 0, 0, 1, 0 } };
		penta.indices = { 0, 1, 2, 3, 4 };
		penta.faceSizes = { 5 };
		s.meshes.push_back(meshOf("q", std::move(quad)));
		s.meshes.push_back(meshOf("p", std::move(penta)));
		const auto diagnostics = run(makeTriangulateStep(), s, ImportSettings {});

		EXPECT_EQ(s.meshes[0].primitives[0].indices.size(), 6uz);
		EXPECT_EQ(s.meshes[1].primitives[0].indices.size(), 9uz);
		EXPECT_TRUE(s.meshes[0].primitives[0].faceSizes.empty());
		ASSERT_EQ(diagnostics.size(), 2uz);
		EXPECT_EQ(engine::diag::formatCode(diagnostics.front().code()->code), "IMP0011");
		EXPECT_NE(diagnostics.front().message().find("2 triangles"), String::npos);
		EXPECT_NE(diagnostics.back().message().find("3 triangles"), String::npos);
	}

	TEST(Triangulate, RejectsOutOfRangeIndex) {
		auto s = NeutralScene {};
		auto bad = Mesh::Primitive {};
		bad.streams[Attribute::ePosition] = Stream { 3, Vector<f32> { 0, 0, 0, 1, 0, 0, 1, 1, 0 } };
		bad.indices = { 0, 1, 2, 7 };
		bad.faceSizes = { 4 };
		s.meshes.push_back(meshOf("bad", std::move(bad)));
		s.meshes.push_back(meshOf("ok", triangleAt(0, 0, 0)));
		const auto diagnostics = run(makeTriangulateStep(), s, ImportSettings {});

		ASSERT_EQ(s.meshes.size(), 1uz);
		EXPECT_EQ(s.meshes[0].name, "ok");
		ASSERT_EQ(diagnostics.size(), 1uz);
		EXPECT_EQ(engine::diag::formatCode(diagnostics.front().code()->code), "IMP0003");
	}

	TEST(ConvertSpace, SkinnedVertexKeepsItsWorldPosition) {
		auto s = NeutralScene {};
		auto p = Mesh::Primitive {};
		p.streams[Attribute::ePosition] = Stream { 3, Vector<f32> { 4, 5, 6, 4, 5, 6, 4, 5, 6 } };
		p.indices = { 0, 1, 2 };
		s.meshes.push_back(meshOf("m", std::move(p)));
		s.nodes.push_back(Node { .name = "joint", .translation = { 1.F, 2.F, 3.F } });
		s.nodes.push_back(Node { .name = "mesh", .mesh = 0, .skin = 0 });
		auto ibm = math::mat4 {};
		for (auto i = 0uz; i < 4; ++i) {
			ibm[i][i] = 1.F;
		}
		ibm[3][0] = -1.F;
		ibm[3][1] = -2.F;
		ibm[3][2] = -3.F;
		s.skins.push_back(Skin { .name = "skin", .joints = { 0 }, .inverseBind = { ibm } });
		auto settings = with("upAxis", SettingValue { String { "+Z" } });
		settings.values.insert_or_assign(String { "unitScale" }, SettingValue { 0.01 });
		run(makeConvertSpaceStep(), s, settings);

		// joint world * IBM * vertex; unconverted this is (4,5,6), converted it must be 0.01 * (4,6,-5)
		const auto& v = positions(s.meshes[0].primitives[0]);
		const auto& m = s.skins[0].inverseBind[0];
		const auto& t = s.nodes[0].translation;
		const f32 in[3] = { v[0], v[1], v[2] };
		const f32 expected[3] = { 0.04F, 0.06F, -0.05F };
		const f32 jt[3] = { t.x, t.y, t.z };
		for (auto i = 0uz; i < 3; ++i) {
			const auto got = jt[i] + m[3][i] + m[0][i] * in[0] + m[1][i] * in[1] + m[2][i] * in[2];
			EXPECT_NEAR(got, expected[i], 1e-5);
		}
	}
}
