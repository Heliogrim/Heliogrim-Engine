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

		Mesh meshOf(const String name_, const Mesh::Primitive p_) {
			auto m = Mesh { .name = name_ };
			m.primitives.push_back(p_);
			return m;
		}

		const Vector<f32>& positions(ref<const Mesh::Primitive> p_) {
			return std::get<Vector<f32>>(p_.streams.at(Attribute::ePosition).data);
		}

		engine::diag::Diagnostics run(ImportStep step_, ref<NeutralScene> scene_, ref<const ImportSettings> settings_) {
			auto pipeline = ImportPipeline {};
			pipeline.add(std::move(step_));
			auto sink = engine::diag::CollectingSink {};
			EXPECT_TRUE(pipeline.run(scene_, settings_, "", None, sink).has_value());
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
		ASSERT_TRUE(pipeline.run(s, with("partsMode", SettingValue { String { "merge" } }), "", None, sink).has_value());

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
		EXPECT_EQ(s.meshes[0].key, "mesh:/#0/#merged");
		EXPECT_EQ(s.meshes[1].key, "mesh:/#1/#merged");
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

	TEST(Normals, RecomputeFlatCube) {
		auto p = Mesh::Primitive {};
		auto pos = Vector<f32> {};
		for (auto i = 0u; i < 8; ++i) {
			pos.push_back(static_cast<f32>(i & 1) * 2.F - 1.F);
			pos.push_back(static_cast<f32>((i >> 1) & 1) * 2.F - 1.F);
			pos.push_back(static_cast<f32>((i >> 2) & 1) * 2.F - 1.F);
		}
		p.streams[Attribute::ePosition] = Stream { 3, std::move(pos) };
		// outward quads, split into two triangles each
		const u32 quads[6][4] = { { 1, 3, 7, 5 }, { 0, 4, 6, 2 }, { 2, 6, 7, 3 }, { 0, 1, 5, 4 }, { 4, 5, 7, 6 }, { 0, 2, 3, 1 } };
		for (const auto& q : quads) {
			p.indices.insert(p.indices.end(), { q[0], q[1], q[2], q[0], q[2], q[3] });
		}
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("cube", std::move(p)));
		run(makeNormalsStep(), s, with("normals", SettingValue { String { "recompute" } }));

		const auto& prim = s.meshes[0].primitives[0];
		const auto& n = std::get<Vector<f32>>(prim.streams.at(Attribute::eNormal).data);
		EXPECT_EQ(n.size(), 24uz * 3);
		EXPECT_EQ(positions(prim).size(), 24uz * 3);
		auto distinct = std::set<std::array<f32, 3>> {};
		for (auto i = 0uz; i < n.size(); i += 3) {
			distinct.insert({ n[i], n[i + 1], n[i + 2] });
		}
		EXPECT_EQ(distinct.size(), 6uz);
		EXPECT_EQ(prim.indices.size(), 36uz);
	}

	TEST(Tangents, RecomputeHandedness) {
		auto p = Mesh::Primitive {};
		auto pos = Vector<f32> {};
		auto nor = Vector<f32> {};
		auto uv = Vector<f32> {};
		for (auto y = 0u; y < 2; ++y) {
			for (auto x = 0u; x < 3; ++x) {
				pos.insert(pos.end(), { static_cast<f32>(x), static_cast<f32>(y), 0.F });
				nor.insert(nor.end(), { 0.F, 0.F, 1.F });
				// the right half runs u back down: a mirrored UV island
				uv.insert(uv.end(), { x == 1 ? 1.F : 0.F, static_cast<f32>(y) });
			}
		}
		p.streams[Attribute::ePosition] = Stream { 3, std::move(pos) };
		p.streams[Attribute::eNormal] = Stream { 3, std::move(nor) };
		p.streams[Attribute::eUv0] = Stream { 2, std::move(uv) };
		p.indices = { 0, 1, 4, 0, 4, 3, 1, 2, 5, 1, 5, 4 };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("strip", std::move(p)));
		run(makeTangentsStep(), s, with("tangents", SettingValue { String { "recompute" } }));

		const auto& prim = s.meshes[0].primitives[0];
		const auto& t = std::get<Vector<f32>>(prim.streams.at(Attribute::eTangent).data);
		ASSERT_EQ(prim.streams.at(Attribute::eTangent).components, 4);
		const auto corner = [&](const std::size_t c_) { return static_cast<std::size_t>(prim.indices[c_]) * 4; };
		EXPECT_NEAR(t[corner(0)], 1.F, 1e-5);
		EXPECT_NEAR(t[corner(0) + 3], 1.F, 1e-5);
		EXPECT_NEAR(t[corner(6)], -1.F, 1e-5);
		EXPECT_NEAR(t[corner(6) + 3], -1.F, 1e-5);
	}

	TEST(Optimize, KeepsTriangleSet) {
		constexpr auto n = 12u;
		auto p = Mesh::Primitive {};
		auto pos = Vector<f32> {};
		for (auto y = 0u; y <= n; ++y) {
			for (auto x = 0u; x <= n; ++x) {
				pos.insert(pos.end(), { static_cast<f32>(x), static_cast<f32>(y), 0.F });
			}
		}
		p.streams[Attribute::ePosition] = Stream { 3, std::move(pos) };
		auto tris = Vector<std::array<u32, 3>> {};
		for (auto y = 0u; y < n; ++y) {
			for (auto x = 0u; x < n; ++x) {
				const auto a = y * (n + 1) + x;
				tris.push_back({ a, a + 1, a + n + 2 });
				tris.push_back({ a, a + n + 2, a + n + 1 });
			}
		}
		auto rng = std::mt19937 { 7 };
		std::ranges::shuffle(tris, rng);
		for (const auto& t : tris) {
			p.indices.insert(p.indices.end(), t.begin(), t.end());
		}

		const auto triangleSet = [](ref<const Mesh::Primitive> p_) {
			const auto& v = positions(p_);
			auto set = Vector<std::array<f32, 9>> {};
			for (auto i = 0uz; i < p_.indices.size(); i += 3) {
				auto corners = Vector<std::array<f32, 3>> {};
				for (auto c = 0uz; c < 3; ++c) {
					const auto k = static_cast<std::size_t>(p_.indices[i + c]) * 3;
					corners.push_back({ v[k], v[k + 1], v[k + 2] });
				}
				std::ranges::sort(corners);
				auto flat = std::array<f32, 9> {};
				for (auto c = 0uz; c < 3; ++c) {
					std::ranges::copy(corners[c], flat.begin() + static_cast<std::ptrdiff_t>(c * 3));
				}
				set.push_back(flat);
			}
			std::ranges::sort(set);
			return set;
		};
		// FIFO cache of 16: misses per triangle
		const auto acmr = [](ref<const Mesh::Primitive> p_) {
			auto cache = std::deque<u32> {};
			auto misses = 0uz;
			for (const auto i : p_.indices) {
				if (std::ranges::find(cache, i) == cache.end()) {
					++misses;
					cache.push_back(i);
					if (cache.size() > 16) {
						cache.pop_front();
					}
				}
			}
			return static_cast<f64>(misses) / static_cast<f64>(p_.indices.size() / 3);
		};

		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("grid", std::move(p)));
		const auto before = triangleSet(s.meshes[0].primitives[0]);
		const auto acmrBefore = acmr(s.meshes[0].primitives[0]);
		run(makeOptimizeStep(), s, ImportSettings {});

		const auto& after = s.meshes[0].primitives[0];
		EXPECT_EQ(triangleSet(after), before);
		EXPECT_LT(acmr(after), acmrBefore * 0.8);

		// vertex fetch order: the first use of each index comes as 0, 1, 2, ...
		auto next = 0u;
		for (const auto i : after.indices) {
			if (i == next) {
				++next;
			} else {
				EXPECT_LT(i, next);
			}
		}
	}

	TEST(Tangents, MatchesAnalyticTangentOnShearedPlane) {
		// Planar quad in z = 0, N = +z, uv = A * (x, y) with A = [[a, b], [c, d]] (sheared, not axis aligned).
		// P = A^-1 * (u, v), so dP/du = (d, -c) / det and dP/dv = (-b, a) / det. On a plane MikkTSpace returns
		// T = normalize(dP/du) (already perpendicular to N) and w = sign(dot(cross(N, T), dP/dv)), here det > 0.
		constexpr auto a = 1.F, b = 0.5F, c = 0.25F, d = 1.F;
		const auto len = std::sqrt(d * d + c * c);
		const f32 tx = d / len, ty = -c / len;
		const auto bx = -b, by = a;
		const f32 w = (-ty * bx + tx * by) >= 0.F ? 1.F : -1.F;

		auto p = Mesh::Primitive {};
		auto pos = Vector<f32> {};
		auto nor = Vector<f32> {};
		auto uv = Vector<f32> {};
		for (const auto& xy : { std::array<f32, 2> { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } }) {
			pos.insert(pos.end(), { xy[0], xy[1], 0.F });
			nor.insert(nor.end(), { 0.F, 0.F, 1.F });
			uv.insert(uv.end(), { a * xy[0] + b * xy[1], c * xy[0] + d * xy[1] });
		}
		p.streams[Attribute::ePosition] = Stream { 3, std::move(pos) };
		p.streams[Attribute::eNormal] = Stream { 3, std::move(nor) };
		p.streams[Attribute::eUv0] = Stream { 2, std::move(uv) };
		p.indices = { 0, 1, 2, 0, 2, 3 };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("sheared", std::move(p)));
		run(makeTangentsStep(), s, with("tangents", SettingValue { String { "recompute" } }));

		const auto& prim = s.meshes[0].primitives[0];
		const auto& t = std::get<Vector<f32>>(prim.streams.at(Attribute::eTangent).data);
		ASSERT_EQ(t.size(), prim.indices.size() == 6 ? 4uz * (t.size() / 4) : 0uz);
		for (auto v = 0uz; v < t.size() / 4; ++v) {
			EXPECT_NEAR(t[v * 4], tx, 1e-5);
			EXPECT_NEAR(t[v * 4 + 1], ty, 1e-5);
			EXPECT_NEAR(t[v * 4 + 2], 0.F, 1e-5);
			EXPECT_NEAR(t[v * 4 + 3], w, 1e-5);
		}
	}

	TEST(Tangents, UntexturedPrimitiveIsKeptWithoutTangents) {
		auto p = triangleAt(0, 0, 0);
		p.streams[Attribute::eNormal] = Stream { 3, Vector<f32> { 0, 0, 1, 0, 0, 1, 0, 0, 1 } };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("plain", std::move(p)));
		const auto diagnostics = run(makeTangentsStep(), s, with("tangents", SettingValue { String { "recompute" } }));

		ASSERT_EQ(s.meshes.size(), 1uz);
		EXPECT_EQ(s.meshes[0].primitives[0].indices.size(), 3uz);
		EXPECT_FALSE(s.meshes[0].primitives[0].streams.contains(Attribute::eTangent));
		ASSERT_EQ(diagnostics.size(), 1uz);
		EXPECT_EQ(engine::diag::formatCode(diagnostics.front().code()->code), "IMP0012");
	}

	TEST(Normals, OutOfRangeIndexWithoutValidateLeavesNormalsUnchanged) {
		auto p = triangleAt(0, 0, 0);
		p.indices = { 0, 1, 9 };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("bad", std::move(p)));
		run(makeNormalsStep(), s, with("normals", SettingValue { String { "recompute" } }));

		ASSERT_EQ(s.meshes.size(), 1uz);
		EXPECT_FALSE(s.meshes[0].primitives[0].streams.contains(Attribute::eNormal));
	}

	TEST(Normals, NonTriangleListWithoutValidateIsLeftAlone) {
		auto p = triangleAt(0, 0, 0);
		p.faceSizes = { 3 };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("poly", std::move(p)));
		run(makeNormalsStep(), s, with("normals", SettingValue { String { "recompute" } }));

		ASSERT_EQ(s.meshes.size(), 1uz);
		EXPECT_FALSE(s.meshes[0].primitives[0].streams.contains(Attribute::eNormal));
	}

	TEST(Tangents, OutOfRangeIndexWithoutValidateReportsInvalid) {
		auto p = triangleAt(0, 0, 0);
		p.streams[Attribute::eNormal] = Stream { 3, Vector<f32> { 0, 0, 1, 0, 0, 1, 0, 0, 1 } };
		p.streams[Attribute::eUv0] = Stream { 2, Vector<f32> { 0, 0, 1, 0, 0, 1 } };
		p.indices = { 0, 1, 9 };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("bad", std::move(p)));
		const auto diagnostics = run(makeTangentsStep(), s, with("tangents", SettingValue { String { "recompute" } }));

		ASSERT_FALSE(diagnostics.empty());
		EXPECT_EQ(engine::diag::formatCode(diagnostics.front().code()->code), "IMP0003");
		for (const auto& m : s.meshes) {
			for (const auto& pr : m.primitives) {
				EXPECT_FALSE(pr.streams.contains(Attribute::eTangent));
			}
		}
	}

	TEST(PartsMode, MirroredBakeFlipsPolygonWinding) {
		auto p = triangleAt(0, 0, 0);
		p.streams[Attribute::ePosition] = Stream { 3, Vector<f32> { 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 2, 0, 0, 3, 0, 0, 2, 1, 0 } };
		p.indices = { 0, 1, 2, 3, 4, 5, 6 };
		p.faceSizes = { 4, 3 };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("A", std::move(p)));
		s.nodes.push_back(Node { .name = "n", .scale = { -1.F, 1.F, 1.F }, .mesh = 0 });
		run(makePartsModeStep(), s, with("partsMode", SettingValue { String { "merge" } }));

		ASSERT_EQ(s.meshes.size(), 1uz);
		const auto expected = Vector<u32> { 0, 3, 2, 1, 4, 6, 5 };
		EXPECT_EQ(s.meshes[0].primitives[0].indices, expected);
	}

	TEST(Normals, SmoothAcrossUvSeam) {
		// two quads folded by 30 degrees, the shared edge x = 1 is duplicated with different uv0
		const auto c = std::cos(std::numbers::pi_v<f32> / 6.F), sn = 0.5F;
		auto p = Mesh::Primitive {};
		p.streams[Attribute::ePosition] = Stream {
			3, Vector<f32> { 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 1, 0, 0, 1 + c, 0, sn, 1 + c, 1, sn, 1, 1, 0 }
		};
		p.streams[Attribute::eUv0] = Stream { 2, Vector<f32> { 0, 0, 1, 0, 1, 1, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1 } };
		p.indices = { 0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7 };
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("fold", std::move(p)));
		run(makeNormalsStep(), s, with("normals", SettingValue { String { "recompute" } }));

		const auto& prim = s.meshes[0].primitives[0];
		const auto& pos = positions(prim);
		const auto& n = std::get<Vector<f32>>(prim.streams.at(Attribute::eNormal).data);
		auto seam = Vector<std::array<f32, 3>> {};
		for (auto v = 0uz; v < pos.size() / 3; ++v) {
			if (pos[v * 3] == 1.F && pos[v * 3 + 1] == 0.F && pos[v * 3 + 2] == 0.F) {
				seam.push_back({ n[v * 3], n[v * 3 + 1], n[v * 3 + 2] });
			}
		}
		ASSERT_EQ(seam.size(), 2uz);
		for (auto i = 0uz; i < 3; ++i) {
			EXPECT_NEAR(seam[0][i], seam[1][i], 1e-6);
		}
		EXPECT_LT(seam[0][2], 0.999F);
	}

	TEST(GeometrySchema, DefaultsTheStepsRead) {
		const auto schema = makeGeometrySchema();
		const auto settings = ImportSettings {};
		EXPECT_EQ(schema.fields.size(), 10uz);
		EXPECT_EQ(settings.get(schema, "upAxis").as<String>(), "keep");
		EXPECT_EQ(settings.get(schema, "unitScale").as<f64>(), 1.0);
		EXPECT_EQ(settings.get(schema, "pivot").as<String>(), "source");
		EXPECT_EQ(settings.get(schema, "partsMode").as<String>(), "perMesh");
		EXPECT_EQ(settings.get(schema, "normals").as<String>(), "fromFile");
		EXPECT_EQ(settings.get(schema, "normalAngle").as<f64>(), 60.0);
		EXPECT_EQ(settings.get(schema, "tangents").as<String>(), "fromFile");
		EXPECT_TRUE(settings.get(schema, "bakeNodeTransform").as<bool>());
		EXPECT_TRUE(settings.get(schema, "foldCollision").as<bool>());
		EXPECT_TRUE(settings.get(schema, "foldLods").as<bool>());
	}

	TEST(VertexRemap, RemapVerticesRebuildsStreamsMorphsAndIndices) {
		auto p = Mesh::Primitive {};
		p.streams[Attribute::ePosition] = Stream { 3, Vector<f32> { 0, 0, 0, 1, 1, 1, 2, 2, 2 } };
		auto morph = MorphTarget {};
		morph.streams[Attribute::ePosition] = Stream { 3, Vector<f32> { 0, 0, 0, 10, 10, 10, 20, 20, 20 } };
		p.morphs.push_back(std::move(morph));
		p.indices = { 0, 1, 2 };

		remapVertices(p, Vector<u32> { 2, 0 }, Vector<u32> { 0, 1, 0 });

		EXPECT_EQ(positions(p), (Vector<f32> { 2, 2, 2, 0, 0, 0 }));
		EXPECT_EQ(std::get<Vector<f32>>(p.morphs[0].streams.at(Attribute::ePosition).data), (Vector<f32> { 20, 20, 20, 0, 0, 0 }));
		EXPECT_EQ(p.indices, (Vector<u32> { 0, 1, 0 }));
	}

	TEST(VertexRemap, DropMorphShadingKeepsPositionDeltas) {
		auto p = Mesh::Primitive {};
		auto morph = MorphTarget {};
		morph.streams[Attribute::ePosition] = Stream { 3, Vector<f32> { 1, 0, 0 } };
		morph.streams[Attribute::eNormal] = Stream { 3, Vector<f32> { 0, 0, 1 } };
		morph.streams[Attribute::eTangent] = Stream { 3, Vector<f32> { 1, 0, 0 } };
		p.morphs.push_back(std::move(morph));

		dropMorphShading(p);

		EXPECT_EQ(p.morphs[0].streams.size(), 1uz);
		EXPECT_TRUE(p.morphs[0].streams.contains(Attribute::ePosition));
	}

	TEST(VertexRemap, ArrayHashIsStableAndKeySensitive) {
		const auto hasher = ArrayHash<3> {};
		const auto a = std::array<u32, 3> { 1, 2, 3 };
		const auto b = std::array<u32, 3> { 1, 2, 4 };
		EXPECT_EQ(hasher(a), hasher(std::array<u32, 3> { 1, 2, 3 }));
		EXPECT_NE(hasher(a), hasher(b));
	}

	TEST(ConvertSpace, XUpToYUp) {
		auto s = NeutralScene {};
		auto p = Mesh::Primitive {};
		p.streams[Attribute::ePosition] = Stream { 3, Vector<f32> { 1, 2, 3, 0, 0, 0, 0, 0, 0 } };
		p.indices = { 0, 1, 2 };
		s.meshes.push_back(meshOf("m", std::move(p)));
		run(makeConvertSpaceStep(), s, with("upAxis", SettingValue { String { "+X" } }));

		const auto& v = positions(s.meshes[0].primitives[0]);
		EXPECT_NEAR(v[0], -2.F, 1e-6);
		EXPECT_NEAR(v[1], 1.F, 1e-6);
		EXPECT_NEAR(v[2], 3.F, 1e-6);
	}

	TEST(ConvertSpace, CenterPivotMovesBoundsCentreToOrigin) {
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("m", triangleAt(0, 0, 0)));
		run(makeConvertSpaceStep(), s, with("pivot", SettingValue { String { "center" } }));

		const auto& v = positions(s.meshes[0].primitives[0]);
		EXPECT_NEAR(v[0], -0.5F, 1e-6);
		EXPECT_NEAR(v[1], -0.5F, 1e-6);
		EXPECT_NEAR(v[2], 0.F, 1e-6);
	}

	TEST(ConvertSpace, BottomPivotKeepsHeightAtMinimum) {
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("m", triangleAt(0, 3, 0)));
		run(makeConvertSpaceStep(), s, with("pivot", SettingValue { String { "bottom" } }));

		const auto& v = positions(s.meshes[0].primitives[0]);
		EXPECT_NEAR(v[0], -0.5F, 1e-6);
		EXPECT_NEAR(v[1], 0.F, 1e-6);
		EXPECT_NEAR(v[7], 1.F, 1e-6);
	}

	TEST(ConvertSpace, PivotWithoutPositionsLeavesTheSceneAlone) {
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("m", Mesh::Primitive {}));
		run(makeConvertSpaceStep(), s, with("pivot", SettingValue { String { "center" } }));

		EXPECT_TRUE(s.meshes[0].primitives[0].streams.empty());
	}

	TEST(FoldParts, CollisionStaysWhenFoldCollisionIsOff) {
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("Rock", triangleAt(0, 0, 0)));
		s.meshes.push_back(meshOf("UCX_Rock_01", triangleAt(0, 0, 0)));
		run(makeFoldPartsStep(), s, with("foldCollision", SettingValue { false }));

		EXPECT_EQ(s.meshes.size(), 2uz);
		EXPECT_TRUE(s.meshes[0].collision.empty());
	}

	TEST(FoldParts, LodStaysWhenFoldLodsIsOff) {
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("Rock", triangleAt(0, 0, 0)));
		s.meshes.push_back(meshOf("Rock_LOD1", triangleAt(0, 0, 0)));
		run(makeFoldPartsStep(), s, with("foldLods", SettingValue { false }));

		EXPECT_EQ(s.meshes.size(), 2uz);
		EXPECT_TRUE(s.meshes[0].lods.empty());
	}

	TEST(PartsMode, MergeKeepsPositionsWhenBakeNodeTransformIsOff) {
		auto s = NeutralScene {};
		s.meshes.push_back(meshOf("A", triangleAt(0, 0, 0)));
		s.nodes.push_back(Node { .name = "na", .translation = { 5.F, 0.F, 0.F }, .mesh = 0 });
		auto settings = with("partsMode", SettingValue { String { "merge" } });
		settings.values.insert_or_assign("bakeNodeTransform", SettingValue { false });
		run(makePartsModeStep(), s, settings);

		ASSERT_EQ(s.meshes.size(), 1uz);
		EXPECT_NEAR(positions(s.meshes[0].primitives[0])[0], 0.F, 1e-6);
	}

	TEST(Optimize, RejectsNonTriangleListWithPartInvalid) {
		auto s = NeutralScene {};
		auto bad = triangleAt(0, 0, 0);
		bad.indices = { 0, 1, 9 };
		s.meshes.push_back(meshOf("bad", std::move(bad)));
		const auto diagnostics = run(makeOptimizeStep(), s, ImportSettings {});

		EXPECT_TRUE(s.meshes.empty());
		ASSERT_EQ(diagnostics.size(), 1uz);
		EXPECT_EQ(engine::diag::formatCode(diagnostics.front().code()->code), "IMP0003");
	}

	TEST(Tangents, RejectsNonTriangleListWithPartInvalid) {
		auto s = NeutralScene {};
		auto bad = triangleAt(0, 0, 0);
		bad.faceSizes = { 3 };
		s.meshes.push_back(meshOf("bad", std::move(bad)));
		const auto diagnostics = run(makeTangentsStep(), s, with("tangents", SettingValue { String { "recompute" } }));

		EXPECT_TRUE(s.meshes.empty());
		ASSERT_EQ(diagnostics.size(), 1uz);
		EXPECT_EQ(engine::diag::formatCode(diagnostics.front().code()->code), "IMP0003");
	}
}
