#include "pch.h"

/**/

#include "IrWording.hpp"

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::engine::accel::lang::ir;
using namespace hg;

namespace AccelLang {
	namespace {
		[[nodiscard]] Opt<String> noIncludes(StringView) {
			return None;
		}

		[[nodiscard]] Module parse(StringView source_, EntryKind entry_ = EntryKind::eVertex) {
			auto res = parseModule("M", source_, entry_, ModuleResolver { noIncludes });
			EXPECT_TRUE(res.has_value()) << (res.has_value() || res.error().empty() ? "" : res.error().front().message());
			return res.has_value() ? std::move(res).value() : Module {};
		}

		/* resolve order 1-3 (no toggles), then slice by the required outputs */
		[[nodiscard]] Module resolved(StringView source_, EntryKind entry_, std::span<const String> outputs_) {
			const auto mod = parse(source_, entry_);
			auto res = resolveToggles(mod, ToggleSet {});
			EXPECT_TRUE(res.has_value());
			return res.has_value() ? slice(*res, outputs_) : Module {};
		}

		[[nodiscard]] Layout layoutOf(
			ref<const Module> mod_,
			ref<const LayoutWeights> weights_ = {},
			ref<const Vector<Layout>> existing_ = {}
		) {
			return assignLayout(computeInterface(mod_), mod_.types, weights_, existing_);
		}

		[[nodiscard]] Opt<SlotAssignment> slotOf(ref<const Layout> layout_, StringView id_) {
			const auto it = std::ranges::find(layout_.slots, id_, &SlotAssignment::id);
			if (it == layout_.slots.end()) {
				return None;
			}
			return *it;
		}

		[[nodiscard]] u32 pushSize(StringView fields_) {
			const auto mod = parse(String("@input (mode = bind, id = \"p\", class = push) block p { ") + String(fields_) + " };\n");
			const auto layout = layoutOf(mod);
			EXPECT_EQ(layout.push.size(), 1uz);
			return layout.push.empty() ? ~0u : layout.push.front().size;
		}

		[[nodiscard]] TypeRef pushType(ref<const Module> mod_) {
			return mod_.bindings.empty() ? TypeRef {} : mod_.bindings.front().type;
		}

		[[nodiscard]] TypeDesc structOf(Vector<FieldDesc> fields_) {
			TypeDesc desc {};
			desc.kind = TypeKind::eStruct;
			desc.fields = std::move(fields_);
			return desc;
		}

		[[nodiscard]] TypeDesc typeOf(TypeKind kind_, u32 bits_ = 32u, u32 n_ = 1u, u32 count_ = 0u) {
			TypeDesc desc {};
			desc.kind = kind_;
			desc.bits = bits_;
			desc.n = n_;
			desc.count = count_;
			return desc;
		}

		[[nodiscard]] InterfaceEntry entry(StringView id_, TypeRef type_, BindMode mode_, BindClass cls_, bool input_ = true) {
			return InterfaceEntry { String(id_), type_, mode_, cls_, false, input_ };
		}

		constexpr auto shadowVertex =
			"@input (mode = bind, id = \"view\", class = storage) block view { f32mat4[4] cascadeViewProj; f32vec4 cascadeDepth; };\n"
			"@input (mode = bind, id = \"model\", class = storage) block model { f32mat4[] model; };\n"
			"@input (mode = bind, id = \"block\", class = push) block push { u32 cascade; };\n"
			"@input (mode = forward, id = \"vertex-position\") f32vec3 local_position;\n"
			"fn main() {\n"
			"\tlet pos = model.model[instance_index] * f32vec4(local_position, 1.0);\n"
			"\tposition = view.cascadeViewProj[push.cascade] * pos;\n"
			"}\n";

		constexpr auto shadowFragment = "@output (mode = forward, id = \"depth\") implicit f32 depth;\n";
	}

	TEST(LayoutTest, BindlessIdsTakeSetZero) {
		const auto mod = parse(
			"@input (mode = bind, id = \"bindless.texture2d\", class = texture) texture2d[] textures;\n"
			"@input (mode = bind, id = \"bindless.sampler\", class = sampler) sampler[] samplers;\n"
			"@input (mode = bind, id = \"data\", class = storage) block data { u32 index; };\n"
			"fn main() {}\n",
			EntryKind::eFragment
		);
		const auto layout = layoutOf(mod);
		ASSERT_EQ(layout.slots.size(), 3uz);
		const auto textures = slotOf(layout, "bindless.texture2d");
		const auto samplers = slotOf(layout, "bindless.sampler");
		const auto data = slotOf(layout, "data");
		ASSERT_TRUE(textures.has_value() && samplers.has_value() && data.has_value());
		EXPECT_EQ(textures->set, 0uL);
		EXPECT_EQ(textures->binding, 0uL);
		EXPECT_EQ(textures->count, 0uL);
		EXPECT_EQ(samplers->set, 0uL);
		EXPECT_EQ(samplers->binding, 4uL);
		EXPECT_EQ(samplers->count, 0uL);
		EXPECT_EQ(data->set, 1uL);
		EXPECT_EQ(data->binding, 0uL);
	}

	TEST(LayoutTest, NoBindlessIdsLayoutUnchanged) {
		const auto layout = layoutOf(parse(shadowVertex));
		ASSERT_EQ(layout.slots.size(), 2uz);
		EXPECT_EQ(layout.slots[0].id, "model");
		EXPECT_EQ(layout.slots[0].set, 0uL);
		EXPECT_EQ(layout.slots[0].binding, 0uL);
		EXPECT_EQ(layout.slots[1].id, "view");
		EXPECT_EQ(layout.slots[1].set, 0uL);
		EXPECT_EQ(layout.slots[1].binding, 1uL);
	}

	TEST(LayoutTest, BindlessSlotSharedAcrossStages) {
		const auto vertex = parse(
			"@input (mode = bind, id = \"bindless.texture2d\", class = texture) texture2d[] textures;\n"
			"@input (mode = bind, id = \"data\", class = storage) block data { u32 index; };\n"
			"fn main() {}\n"
		);
		const auto fragment = parse(
			"@input (mode = bind, id = \"bindless.texture2d\", class = texture) texture2d[] textures;\n"
			"fn main() {}\n",
			EntryKind::eFragment
		);
		const Vector<Vector<InterfaceEntry>> stages { computeInterface(vertex), computeInterface(fragment) };
		const Vector<Vector<TypeDesc>> types { vertex.types, fragment.types };
		const auto layouts = assignPipelineLayout(stages, types, {});
		ASSERT_TRUE(layouts.has_value());
		for (const auto& layout : *layouts) {
			const auto slot = slotOf(layout, "bindless.texture2d");
			ASSERT_TRUE(slot.has_value());
			EXPECT_EQ(slot->set, 0uL);
			EXPECT_EQ(slot->binding, 0uL);
		}
	}

	TEST(LayoutTest, BindlessExistingLayoutNotReusedWithoutBindlessIds) {
		const auto bindless = layoutOf(parse(
			"@input (mode = bind, id = \"bindless.texture2d\", class = texture) texture2d[] textures;\n"
			"@input (mode = bind, id = \"data\", class = storage) block data { u32 index; };\n"
			"fn main() {}\n"
		));
		const auto plain = parse("@input (mode = bind, id = \"data\", class = storage) block data { u32 index; };\nfn main() {}\n");
		const auto data = slotOf(layoutOf(plain, {}, { bindless }), "data");
		ASSERT_TRUE(data.has_value());
		EXPECT_EQ(data->set, 0uL);
	}

	TEST(LayoutTest, BindlessLayoutNeverReusesSetZeroOfAPlainLayout) {
		const auto plain = layoutOf(parse("@input (mode = bind, id = \"data\", class = storage) block data { u32 index; };\nfn main() {}\n"));
		const auto mod = parse(
			"@input (mode = bind, id = \"bindless.texture2d\", class = texture) texture2d[] textures;\n"
			"@input (mode = bind, id = \"data\", class = storage) block data { u32 index; };\n"
			"fn main() {}\n"
		);
		const auto data = slotOf(layoutOf(mod, {}, { plain }), "data");
		ASSERT_TRUE(data.has_value());
		EXPECT_EQ(data->set, 1uL);
	}

	TEST(LayoutTest, SpecConstantIdsAreDeterministic) {
		const auto mod = parse(
			"@spec (id = \"b\") const B: u32 = 2u;\n"
			"@spec (id = \"a\") const A: u32 = 1u;\n"
			"const PLAIN: u32 = 3u;\n"
			"fn main() {}\n",
			EntryKind::eFragment
		);
		const auto constants = assignSpecConstants(mod.constants);
		ASSERT_EQ(constants.size(), 2uz);
		EXPECT_EQ(constants[0], (SpecConstant { "a", 0uL }));
		EXPECT_EQ(constants[1], (SpecConstant { "b", 1uL }));
		EXPECT_EQ(constants, assignSpecConstants(mod.constants));
	}

	TEST(SliceTest, SparseSampleWritesKeepTheStatement) {
		constexpr auto prelude =
			"@input (mode = bind, id = \"t2\", class = texture) texture2d t2;\n"
			"@input (mode = bind, id = \"smp\", class = sampler) sampler smp;\n"
			"@input (mode = forward, id = \"uv\") f32vec2 uv;\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"@output (mode = forward, id = \"other\") f32vec4 other;\n";
		const auto outputs = std::array { String("color") };
		const auto sparseStmts = [](ref<const Module> m_) {
			return std::ranges::count_if(
				m_.stmts,
				[&](ref<const Stmt> s_) {
					return (s_.lhs.index < m_.exprs.size() && m_.exprs[s_.lhs.index].name == "sample_sparse") ||
						(s_.rhs.index < m_.exprs.size() && m_.exprs[s_.rhs.index].name == "sample_sparse");
				}
			);
		};

		const auto unusedResult = resolved(
			String { prelude } +
			"fn main() {\n\tlet texel = f32vec4(0.0);\n\tlet r = sample_sparse(t2, smp, uv, texel);\n\tcolor = texel;\n\tother = f32vec4(1.0);\n}\n",
			EntryKind::eFragment,
			outputs
		);
		EXPECT_EQ(sparseStmts(unusedResult), 1);

		const auto bare = resolved(
			String { prelude } +
			"fn main() {\n\tlet texel = f32vec4(0.0);\n\tsample_sparse(t2, smp, uv, texel);\n\tcolor = texel;\n\tother = f32vec4(1.0);\n}\n",
			EntryKind::eFragment,
			outputs
		);
		EXPECT_EQ(sparseStmts(bare), 1);
	}

	TEST(InterfaceTest, ShadowVertexInterfaceIsExact) {
		const auto vertex = resolved(shadowVertex, EntryKind::eVertex, {});
		const auto vs = computeInterface(vertex);
		ASSERT_EQ(vs.size(), 4uz);

		const auto expect = [](ref<const InterfaceEntry> e_, StringView id_, BindMode mode_, BindClass cls_, bool implicit_, bool input_) {
			EXPECT_EQ(e_.id, id_);
			EXPECT_EQ(e_.mode, mode_) << id_;
			EXPECT_EQ(e_.cls, cls_) << id_;
			EXPECT_EQ(e_.implicit, implicit_) << id_;
			EXPECT_EQ(e_.input, input_) << id_;
		};
		expect(vs[0], "block", BindMode::eBind, BindClass::ePushConstant, false, true);
		expect(vs[1], "model", BindMode::eBind, BindClass::eStorageBuffer, false, true);
		expect(vs[2], "vertex-position", BindMode::eForward, BindClass::eNone, false, true);
		expect(vs[3], "view", BindMode::eBind, BindClass::eStorageBuffer, false, true);

		const auto outputs = std::array { String("depth") };
		const auto fragment = resolved(shadowFragment, EntryKind::eFragment, outputs);
		const auto fs = computeInterface(fragment);
		ASSERT_EQ(fs.size(), 1uz);
		expect(fs[0], "depth", BindMode::eForward, BindClass::eNone, true, false);

		const auto layout = assignLayout(vs, vertex.types, {});
		EXPECT_EQ(layout.slots.size(), 2uz);
		EXPECT_EQ(layout.inputLocations, (Vector<u32> { 0u }));
		ASSERT_EQ(layout.push.size(), 1uz);
		EXPECT_EQ(layout.push[0].id, "block");
	}

	TEST(InterfaceTest, InputsPrecedeOutputsThenById) {
		const auto mod = parse(
			"@output (mode = forward, id = \"a-out\") f32vec4 o;\n"
			"@input (mode = forward, id = \"z\") f32 z;\n"
			"@input (mode = forward, id = \"b\") f32 b;\n"
		);
		const auto entries = computeInterface(mod);
		ASSERT_EQ(entries.size(), 3uz);
		EXPECT_EQ(entries[0].id, "b");
		EXPECT_EQ(entries[1].id, "z");
		EXPECT_EQ(entries[2].id, "a-out");
		EXPECT_FALSE(entries[2].input);
	}

	TEST(LayoutTest, IsDeterministicUnderShuffledDeclarationOrder) {
		const std::array<StringView, 5> decls {
			"@input (mode = bind, id = \"camera\", class = storage) block camera { f32mat4 vp; };\n",
			"@input (mode = bind, id = \"albedo\", class = texture) texture2d albedo;\n",
			"@input (mode = bind, id = \"lights\", class = uniform) block lights { f32vec4[4] color; u32 count; };\n",
			"@input (mode = bind, id = \"push\", class = push) block push { f32vec2 translate; f32vec2 scale; };\n",
			"@input (mode = forward, id = \"uv\") f32vec2 uv;\n@input (mode = forward, id = \"normal\") f32vec3 normal;\n"
		};
		const auto build = [&](std::array<u32, 5> order_) {
			String source {};
			for (const auto i : order_) {
				source += decls[i];
			}
			return layoutOf(parse(source));
		};

		const auto a = build({ 0u, 1u, 2u, 3u, 4u });
		const auto b = build({ 4u, 3u, 2u, 1u, 0u });
		const auto c = build({ 2u, 4u, 0u, 3u, 1u });
		EXPECT_EQ(a, b);
		EXPECT_EQ(a, c);
		ASSERT_EQ(a.slots.size(), 3uz);
		EXPECT_EQ(a.inputLocations, (Vector<u32> { 0u, 1u }));
	}

	TEST(LayoutTest, PacksWithoutGaps) {
		const auto layout = layoutOf(
			parse(
				"@input (mode = bind, id = \"a\", class = storage) block a { f32 x; };\n"
				"@input (mode = bind, id = \"b\", class = storage) block b { f32 y; };\n"
				"@input (mode = bind, id = \"c\", class = uniform) block c { f32 z; };\n"
			)
		);
		ASSERT_EQ(layout.slots.size(), 3uz);
		for (auto i = 0u; i < 3u; ++i) {
			EXPECT_EQ(layout.slots[i].set, 0u);
			EXPECT_EQ(layout.slots[i].binding, i);
		}
		// class grouping: uniform before storage, then by id
		EXPECT_EQ(layout.slots[0].id, "c");
		EXPECT_EQ(layout.slots[1].id, "a");
		EXPECT_EQ(layout.slots[2].id, "b");
	}

	TEST(LayoutTest, GroupsBindingsByClassInSetZero) {
		const auto layout = layoutOf(
			parse(
				"@input (mode = bind, id = \"s\", class = sampler) sampler s;\n"
				"@input (mode = bind, id = \"t\", class = texture) texture2d t;\n"
				"@input (mode = bind, id = \"b\", class = storage) block b { f32 x; };\n"
				"@input (mode = bind, id = \"u\", class = uniform) block u { f32 y; };\n"
			)
		);
		ASSERT_EQ(layout.slots.size(), 4uz);
		const std::array<StringView, 4> ids { "u", "b", "t", "s" };
		for (auto i = 0u; i < 4u; ++i) {
			EXPECT_EQ(layout.slots[i].id, ids[i]);
			EXPECT_EQ(layout.slots[i].set, 0u);
			EXPECT_EQ(layout.slots[i].binding, i);
		}
	}

	TEST(LayoutTest, ReusesIdenticalBindingAcrossShadersEvenWithSkip) {
		const auto first = layoutOf(
			parse(
				"@input (mode = bind, id = \"camera\", class = storage) block camera { f32mat4 vp; };\n"
				"@input (mode = bind, id = \"model\", class = storage) block model { f32mat4[] model; };\n"
			)
		);
		ASSERT_EQ(slotOf(first, "model")->binding, 1u);

		const auto second = parse("@input (mode = bind, id = \"model\", class = storage) block model { f32mat4[] model; };\n");
		const auto existing = Vector<Layout> { first };

		// skip is cheap: reuse binding 1, leaving 0 unused
		const auto reused = layoutOf(second, LayoutWeights { 1.0f, 4.0f, 8.0f }, existing);
		ASSERT_TRUE(slotOf(reused, "model").has_value());
		EXPECT_EQ(slotOf(reused, "model")->set, 0u);
		EXPECT_EQ(slotOf(reused, "model")->binding, 1u);

		// extra layout is cheap: a new packed binding
		const auto fresh = layoutOf(second, LayoutWeights { 8.0f, 4.0f, 8.0f }, existing);
		EXPECT_EQ(slotOf(fresh, "model")->binding, 0u);

		// a different type is never identical
		const auto other = parse("@input (mode = bind, id = \"model\", class = storage) block model { f32vec4[] model; };\n");
		EXPECT_EQ(slotOf(layoutOf(other, {}, existing), "model")->binding, 0u);

		// a different class is never identical
		const auto uniform = parse("@input (mode = bind, id = \"camera\", class = uniform) block camera { f32mat4 vp; };\n");
		EXPECT_EQ(slotOf(layoutOf(uniform, {}, existing), "camera")->binding, 0u);
	}

	TEST(LayoutTest, OpensNewSetWhenCheaperThanAccumulatedSkips) {
		const auto first = layoutOf(
			parse(
				"@input (mode = bind, id = \"a\", class = storage) block a { f32 a; };\n"
				"@input (mode = bind, id = \"b\", class = storage) block b { u32 b; };\n"
				"@input (mode = bind, id = \"c\", class = storage) block c { s32 c; };\n"
				"@input (mode = bind, id = \"d\", class = storage) block d { f32vec2 d; };\n"
			)
		);
		ASSERT_EQ(slotOf(first, "d")->binding, 3u);
		const auto second = parse(
			"@input (mode = bind, id = \"d\", class = storage) block d { f32vec2 d; };\n"
			"@input (mode = bind, id = \"e\", class = storage) block e { f32vec3 e; };\n"
		);
		const auto existing = Vector<Layout> { first };

		// skipping 3 slots (cost 3) is cheaper than a new layout (4), and a new set (2) is cheaper than the skips
		const auto split = layoutOf(second, LayoutWeights { 1.0f, 4.0f, 2.0f }, existing);
		EXPECT_EQ(slotOf(split, "d")->set, 0u);
		EXPECT_EQ(slotOf(split, "d")->binding, 3u);
		EXPECT_EQ(slotOf(split, "e")->set, 1u);
		EXPECT_EQ(slotOf(split, "e")->binding, 0u);

		// default: a new set costs more than the skips, `e` follows in set 0
		const auto packed = layoutOf(second, {}, existing);
		EXPECT_EQ(slotOf(packed, "e")->set, 0u);
		EXPECT_EQ(slotOf(packed, "e")->binding, 4u);
	}

	TEST(LayoutTest, SkipCostCountsOnlyHolesLeft) {
		// existing: p:Y@0, q:X@1
		const auto first = layoutOf(
			parse(
				"@input (mode = bind, id = \"p\", class = storage) block p { u32 y; };\n"
				"@input (mode = bind, id = \"q\", class = storage) block q { f32 x; };\n"
			)
		);
		ASSERT_EQ(slotOf(first, "q")->binding, 1u);
		const auto second = parse(
			"@input (mode = bind, id = \"a\", class = storage) block a { f32 x; };\n"
			"@input (mode = bind, id = \"b\", class = storage) block b { u32 y; };\n"
			"@input (mode = bind, id = \"c\", class = storage) block c { s32 z; };\n"
		);
		const auto existing = Vector<Layout> { first };

		// set 0 ends gap-free, so even a very cheap new set is not opened
		const auto cheapSet = layoutOf(second, LayoutWeights { 1.0f, 4.0f, 0.5f }, existing);
		EXPECT_EQ(slotOf(cheapSet, "a")->binding, 1u);
		EXPECT_EQ(slotOf(cheapSet, "b")->binding, 0u);
		EXPECT_EQ(slotOf(cheapSet, "c")->set, 0u);
		EXPECT_EQ(slotOf(cheapSet, "c")->binding, 2u);

		// `b` takes @0 first, so `a` skips nothing and is reused even when one skip would cost a new layout
		const auto cheapLayout = layoutOf(second, LayoutWeights { 1.0f, 1.0f, 8.0f }, existing);
		EXPECT_EQ(slotOf(cheapLayout, "a")->binding, 1u);
		EXPECT_EQ(slotOf(cheapLayout, "b")->binding, 0u);
		EXPECT_EQ(slotOf(cheapLayout, "c")->binding, 2u);
	}

	TEST(LayoutTest, EmptyInterface) {
		const auto layout = assignLayout({}, {}, {});
		EXPECT_TRUE(layout.slots.empty());
		EXPECT_TRUE(layout.push.empty());
		EXPECT_TRUE(layout.inputLocations.empty());
	}

	TEST(LayoutTest, DuplicateIdsCollapseDeterministically) {
		const auto mod = parse(
			"@input (mode = bind, id = \"x\", class = storage) block x { f32 x; };\n"
			"@input (mode = bind, id = \"y\", class = uniform) block y { f32 y; };\n"
		);
		auto entries = computeInterface(mod);
		ASSERT_EQ(entries.size(), 2uz);
		entries.emplace_back(entry("x", entries[1].type, BindMode::eBind, BindClass::eUniformBuffer));
		entries.emplace_back(entry("x", entries[0].type, BindMode::eBind, BindClass::eStorageBuffer));

		const auto forward = assignLayout(entries, mod.types, {});
		std::ranges::reverse(entries);
		const auto backward = assignLayout(entries, mod.types, {});
		EXPECT_EQ(forward, backward);
		ASSERT_EQ(forward.slots.size(), 2uz);
		// the first in (id, class) order wins: uniform `x` with the type of `y`
		EXPECT_EQ(slotOf(forward, "x")->identity, slotOf(forward, "y")->identity);
	}

	TEST(LayoutTest, SkipsBindEntriesWithoutClass) {
		const auto mod = parse("@input (mode = bind, id = \"x\") block x { f32 x; };\n");
		const auto entries = computeInterface(mod);
		ASSERT_EQ(entries.size(), 1uz);
		EXPECT_EQ(entries[0].cls, BindClass::eNone);
		const auto layout = assignLayout(entries, mod.types, {});
		EXPECT_TRUE(layout.slots.empty());
		EXPECT_TRUE(layout.push.empty());
	}

	TEST(LayoutTest, PushRangeSizeFromType) {
		const auto shadow = layoutOf(resolved(shadowVertex, EntryKind::eVertex, {}));
		ASSERT_EQ(shadow.push.size(), 1uz);
		EXPECT_EQ(shadow.push[0].offset, 0u);
		EXPECT_EQ(shadow.push[0].size, 4u);

		const auto ui = parse("@input (mode = bind, id = \"meta\", class = push) block meta { f32vec2 translate; f32vec2 scale; };\n");
		const auto layout = layoutOf(ui);
		ASSERT_EQ(layout.push.size(), 1uz);
		EXPECT_EQ(layout.push[0].offset, 0u);
		EXPECT_EQ(layout.push[0].size, 16u);
		EXPECT_EQ(std430Offsets(ui.types, pushType(ui)), (Vector<u32> { 0u, 8u }));
	}

	TEST(LayoutTest, PushRangesPackInIdOrder) {
		const auto layout = layoutOf(
			parse(
				"@input (mode = bind, id = \"b\", class = push) block b { f32vec2 v; };\n"
				"@input (mode = bind, id = \"a\", class = push) block a { u32 x; };\n"
			)
		);
		ASSERT_EQ(layout.push.size(), 2uz);
		EXPECT_EQ(layout.push[0].id, "a");
		EXPECT_EQ(layout.push[0].offset, 0u);
		EXPECT_EQ(layout.push[0].size, 4u);
		EXPECT_EQ(layout.push[1].id, "b");
		EXPECT_EQ(layout.push[1].offset, 8u);
		EXPECT_EQ(layout.push[1].size, 8u);
	}

	TEST(LayoutTest, Std430SizesAndAlignment) {
		EXPECT_EQ(pushSize("f32vec3 a; f32 b;"), 16u);
		EXPECT_EQ(pushSize("f32 a; f32vec3 b;"), 32u);
		EXPECT_EQ(pushSize("f32mat4 m;"), 64u);
		EXPECT_EQ(pushSize("f32[3] a;"), 12u);
		EXPECT_EQ(pushSize("f32vec3[2] a;"), 32u);
		EXPECT_EQ(pushSize("bool a; u32 b;"), 8u);
		EXPECT_EQ(pushSize("f32vec4[4] a; u32 b;"), 80u);
		// u8 is 1 byte; the range rounds up to Vulkan's 4-byte granularity
		EXPECT_EQ(pushSize("u8 a;"), 4u);
		EXPECT_EQ(pushSize("u8 a; u8vec4 b;"), 8u);

		const auto nested = parse(
			"struct Inner { f32vec2 v; };\n"
			"@input (mode = bind, id = \"p\", class = push) block p { f32 a; Inner b; };\n"
		);
		EXPECT_EQ(std430Offsets(nested.types, pushType(nested)), (Vector<u32> { 0u, 8u }));
		ASSERT_EQ(layoutOf(nested).push.size(), 1uz);
		EXPECT_EQ(layoutOf(nested).push[0].size, 16u);
	}

	TEST(LayoutTest, UnsizedArrayOnlyAsLastStorageMember) {
		const auto storage = parse("@input (mode = bind, id = \"s\", class = storage) block s { u32 count; f32vec4[] items; };\n");
		EXPECT_EQ(std430Offsets(storage.types, pushType(storage)), (Vector<u32> { 0u, 16u }));
		EXPECT_EQ(layoutOf(storage).slots.size(), 1uz);

		const auto notLast = parse("@input (mode = bind, id = \"s\", class = storage) block s { f32vec4[] items; u32 count; };\n");
		EXPECT_TRUE(std430Offsets(notLast.types, pushType(notLast)).empty());

		// a push range has a fixed size: unsized is a safe 0
		EXPECT_EQ(pushSize("u32 count; f32[] items;"), 0u);
	}

	TEST(LayoutTest, ForwardInputLocations) {
		const auto layout = layoutOf(
			parse(
				"@input (mode = forward, id = \"a\") f32vec3 a;\n"
				"@input (mode = forward, id = \"b\") f32mat4 b;\n"
				"@input (mode = forward, id = \"c\") f32[3] c;\n"
				"@input (mode = forward, id = \"d\") f32 d;\n"
				"@output (mode = forward, id = \"e\") f32vec4 e;\n"
			)
		);
		EXPECT_EQ(layout.inputLocations, (Vector<u32> { 0u, 1u, 5u, 8u }));
		EXPECT_TRUE(layout.slots.empty());
	}

	TEST(LayoutTest, HostileTypeTableIsSafe) {
		Vector<TypeDesc> types {};
		// 0: struct referencing itself
		types.emplace_back(structOf({ FieldDesc { "self", TypeRef { 0u } } }));
		// 1: struct with an out-of-range field
		types.emplace_back(structOf({ FieldDesc { "bad", TypeRef { 99u } } }));
		// 2: array of an unset element
		types.emplace_back(typeOf(TypeKind::eArray, 32u, 1u, 2u));
		// 3: vector with a bogus width
		types.emplace_back(typeOf(TypeKind::eVector, 7u, 9u));
		// 4: mutual cycle 4 -> 5 -> 4
		types.emplace_back(structOf({ FieldDesc { "x", TypeRef { 5u } } }));
		types.emplace_back(structOf({ FieldDesc { "y", TypeRef { 4u } } }));

		Vector<InterfaceEntry> entries {};
		for (auto i = 0u; i < 6u; ++i) {
			entries.emplace_back(entry(String("p") + std::to_string(i), TypeRef { i }, BindMode::eBind, BindClass::ePushConstant));
			entries.emplace_back(entry(String("s") + std::to_string(i), TypeRef { i }, BindMode::eBind, BindClass::eStorageBuffer));
			EXPECT_TRUE(std430Offsets(types, TypeRef { i }).empty()) << i;
		}
		entries.emplace_back(entry("unset", TypeRef {}, BindMode::eBind, BindClass::ePushConstant));
		entries.emplace_back(entry("far", TypeRef { 1000u }, BindMode::eForward, BindClass::eNone));

		const auto layout = assignLayout(entries, types, {});
		ASSERT_EQ(layout.push.size(), 7uz);
		for (const auto& range : layout.push) {
			EXPECT_EQ(range.size, 0u) << range.id;
		}
		EXPECT_EQ(layout.slots.size(), 6uz);
		EXPECT_EQ(layout.inputLocations, (Vector<u32> { 0u }));

		// bad slots never match each other across shaders, even when skipping is free
		ASSERT_EQ(slotOf(layout, "s5")->binding, 5u);
		const auto again = assignLayout(
			Vector<InterfaceEntry> { entry("s5", TypeRef { 5u }, BindMode::eBind, BindClass::eStorageBuffer) },
			types,
			LayoutWeights { 0.0f, 4.0f, 8.0f },
			Vector<Layout> { layout }
		);
		EXPECT_EQ(slotOf(again, "s5")->binding, 0u);
	}

	TEST(LayoutTest, DeepAndExplosiveTypesTerminate) {
		// 1000 nested structs exceed the depth limit
		Vector<TypeDesc> deep {};
		deep.emplace_back(typeOf(TypeKind::eScalar));
		for (auto i = 1u; i < 1000u; ++i) {
			deep.emplace_back(structOf({ FieldDesc { "x", TypeRef { i - 1u } } }));
		}
		EXPECT_TRUE(std430Offsets(deep, TypeRef { 999u }).empty());
		EXPECT_EQ(std430Offsets(deep, TypeRef { 100u }), (Vector<u32> { 0u }));

		// 64 levels of two fields each: memoized, and its 2^66-byte size overflows to a safe 0
		Vector<TypeDesc> wide {};
		wide.emplace_back(typeOf(TypeKind::eScalar));
		for (auto i = 1u; i <= 64u; ++i) {
			wide.emplace_back(structOf({ FieldDesc { "l", TypeRef { i - 1u } }, FieldDesc { "r", TypeRef { i - 1u } } }));
		}
		const auto layout = assignLayout(
			Vector<InterfaceEntry> { entry("p", TypeRef { 64u }, BindMode::eBind, BindClass::ePushConstant) },
			wide,
			{}
		);
		ASSERT_EQ(layout.push.size(), 1uz);
		EXPECT_EQ(layout.push[0].size, 0u);
	}

	namespace {
		/* type tables that put the same struct at different indices */
		[[nodiscard]] Vector<TypeDesc> cameraTypes(bool padded_) {
			Vector<TypeDesc> types {};
			if (padded_) {
				types.emplace_back(typeOf(TypeKind::eVector, 32u, 3u));
			}
			types.emplace_back(typeOf(TypeKind::eScalar));
			types.emplace_back(structOf({ FieldDesc { "x", TypeRef { padded_ ? 1u : 0u } } }));
			return types;
		}
	}

	TEST(LayoutTest, SharedIdGetsOneSlotAcrossStages) {
		const auto t0 = cameraTypes(false);
		const auto t1 = cameraTypes(true);
		const Vector<InterfaceEntry> s0 {
			entry("camera", TypeRef { 1u }, BindMode::eBind, BindClass::eUniformBuffer),
			entry("model", TypeRef { 1u }, BindMode::eBind, BindClass::eStorageBuffer),
		};
		const Vector<InterfaceEntry> s1 {
			entry("camera", TypeRef { 2u }, BindMode::eBind, BindClass::eUniformBuffer),
			entry("zeta", TypeRef { 2u }, BindMode::eBind, BindClass::eStorageBuffer),
		};
		const std::array stages { s0, s1 };
		const std::array types { t0, t1 };
		const auto res = assignPipelineLayout(stages, types, {});
		ASSERT_TRUE(res.has_value());
		ASSERT_EQ(res->size(), 2uz);

		const auto a = slotOf((*res)[0], "camera");
		const auto b = slotOf((*res)[1], "camera");
		ASSERT_TRUE(a.has_value() && b.has_value());
		EXPECT_EQ(*a, *b);
		EXPECT_EQ((*res)[0].slots.size(), 2uz);
		EXPECT_EQ((*res)[1].slots.size(), 2uz);
		EXPECT_FALSE(slotOf((*res)[0], "zeta").has_value());
		EXPECT_NE(slotOf((*res)[0], "model")->binding, slotOf((*res)[1], "zeta")->binding);
	}

	TEST(LayoutTest, SharedIdTypeMismatchNamesStages) {
		const auto t0 = cameraTypes(false);
		const auto t1 = cameraTypes(true);
		const Vector<InterfaceEntry> s0 { entry("camera", TypeRef { 1u }, BindMode::eBind, BindClass::eUniformBuffer) };
		const Vector<InterfaceEntry> s1 { entry("camera", TypeRef { 0u }, BindMode::eBind, BindClass::eUniformBuffer) };
		const std::array stages { s0, s1 };
		const std::array types { t0, t1 };
		const auto res = assignPipelineLayout(stages, types, {});
		ASSERT_FALSE(res.has_value());
		ASSERT_FALSE(res.error().empty());
		expectWording(res.error().front());
		EXPECT_NE(res.error().front().message().find("camera"), String::npos);
		expectWording(res.error().front());
		EXPECT_NE(res.error().front().message().find("stage 0"), String::npos);
		expectWording(res.error().front());
		EXPECT_NE(res.error().front().message().find("stage 1"), String::npos);
	}

	TEST(LayoutTest, SharedIdTypeMismatchHasItsCode) {
		const Vector<InterfaceEntry> s0 { entry("camera", TypeRef { 1u }, BindMode::eBind, BindClass::eUniformBuffer) };
		const Vector<InterfaceEntry> s1 { entry("camera", TypeRef { 0u }, BindMode::eBind, BindClass::eUniformBuffer) };
		const std::array stages { s0, s1 };
		const std::array types { cameraTypes(false), cameraTypes(true) };
		const auto res = assignPipelineLayout(stages, types, {});
		ASSERT_FALSE(res.has_value());
		ASSERT_FALSE(res.error().empty());
		EXPECT_EQ(res.error().front().code()->key, "binding-slot-conflict");
	}

	namespace {
		[[nodiscard]] String textureDecl(const StringView id_, const StringView type_, const StringView cls_ = "texture") {
			return "@input (mode = bind, id = \"" + String(id_) + "\", class = " + String(cls_) + ") " + String(type_) + " " + String(id_) +
				";\n";
		}
	}

	TEST(LayoutTest, DescriptorArraySlotCarriesCount) {
		const auto layout = layoutOf(
			parse(
				textureDecl("a", "texture2d[4]") + textureDecl("b", "sampler[16]", "sampler") + textureDecl("c", "texture2d[]") +
				textureDecl("d", "texture2d")
			)
		);
		ASSERT_EQ(layout.slots.size(), 4uz);
		EXPECT_EQ(slotOf(layout, "a")->count, 4u);
		EXPECT_EQ(slotOf(layout, "b")->count, 16u);
		EXPECT_EQ(slotOf(layout, "c")->count, 0u);
		EXPECT_EQ(slotOf(layout, "d")->count, 1u);
		for (const auto& slot : layout.slots) {
			EXPECT_FALSE(slot.identity.empty()) << slot.id;
		}
	}

	TEST(LayoutTest, SlotsWithDifferentCountsAreNotShared) {
		const auto first = layoutOf(parse(textureDecl("a", "texture2d[4]")));
		const auto second = layoutOf(parse(textureDecl("a", "texture2d[8]")), {}, Vector<Layout> { first });
		EXPECT_NE(slotOf(first, "a")->identity, slotOf(second, "a")->identity);
		EXPECT_EQ(slotOf(second, "a")->count, 8u);
		const auto same = layoutOf(parse(textureDecl("a", "texture2d[4]")), {}, Vector<Layout> { first });
		EXPECT_EQ(slotOf(same, "a")->identity, slotOf(first, "a")->identity);

		// reuse must not hand out the [4] slot to a [8] binding, even at the same id
		const auto both = layoutOf(
			parse(textureDecl("a", "texture2d[4]") + textureDecl("b", "texture2d[8]")),
			LayoutWeights { 1.0f, 4.0f, 8.0f },
			Vector<Layout> { first }
		);
		EXPECT_EQ(slotOf(both, "a")->binding, slotOf(first, "a")->binding);
		EXPECT_NE(slotOf(both, "b")->binding, slotOf(both, "a")->binding);
	}

	TEST(LayoutTest, RuntimeArrayKeepsItsPlace) {
		const auto layout = layoutOf(parse(textureDecl("a", "texture2d[]") + textureDecl("b", "texture2d")));
		EXPECT_EQ(slotOf(layout, "a")->binding, 0u);
		EXPECT_EQ(slotOf(layout, "b")->binding, 1u);
		EXPECT_EQ(slotOf(layout, "a")->count, 0u);
	}

	TEST(LayoutTest, SharedDescriptorArrayCountMismatchNamesStages) {
		const auto vertex = parse(textureDecl("a", "texture2d[4]"), EntryKind::eVertex);
		const auto fragment = parse(textureDecl("a", "texture2d[]"), EntryKind::eFragment);
		const std::array stages { computeInterface(vertex), computeInterface(fragment) };
		const std::array types { vertex.types, fragment.types };
		const auto res = assignPipelineLayout(stages, types, {});
		ASSERT_FALSE(res.has_value());
		ASSERT_FALSE(res.error().empty());
		EXPECT_EQ(res.error().front().code()->key, "binding-slot-conflict");
		expectWording(res.error().front());
		EXPECT_NE(res.error().front().message().find("stage 0"), String::npos);
		EXPECT_NE(res.error().front().message().find("stage 1"), String::npos);
	}

	TEST(LayoutTest, SpecConstantTypeClashHasItsCode) {
		const auto types = cameraTypes(false);
		ConstantDecl x {};
		x.name = "z";
		x.type = TypeRef { 0u };
		x.specId = SomeVal<String>("c");
		ConstantDecl y = x;
		y.type = TypeRef { 1u };
		const Vector<ConstantDecl> s0 { x };
		const Vector<ConstantDecl> s1 { y };
		const std::array constants { s0, s1 };
		const std::array tables { types, types };
		const auto res = assignPipelineSpecConstants(constants, tables);
		ASSERT_FALSE(res.has_value());
		ASSERT_FALSE(res.error().empty());
		EXPECT_EQ(res.error().front().code()->key, "spec-constant-conflict");
	}

	TEST(LayoutTest, SharedPushIdWithOtherTypeOfSameSizeIsRejected) {
		/* both 16 bytes, different structure */
		Vector<TypeDesc> t0 {};
		t0.emplace_back(typeOf(TypeKind::eVector, 32u, 4u));
		t0.emplace_back(structOf({ FieldDesc { "x", TypeRef { 0u } } }));
		Vector<TypeDesc> t1 {};
		t1.emplace_back(typeOf(TypeKind::eVector, 32u, 2u));
		t1.emplace_back(structOf({ FieldDesc { "x", TypeRef { 0u } }, FieldDesc { "y", TypeRef { 0u } } }));

		const Vector<InterfaceEntry> s0 { entry("p", TypeRef { 1u }, BindMode::eBind, BindClass::ePushConstant) };
		const Vector<InterfaceEntry> s1 { entry("p", TypeRef { 1u }, BindMode::eBind, BindClass::ePushConstant) };
		const std::array stages { s0, s1 };
		const std::array types { t0, t1 };
		const auto res = assignPipelineLayout(stages, types, {});
		ASSERT_FALSE(res.has_value());
		expectWording(res.error().front());
		EXPECT_NE(res.error().front().message().find("'p'"), String::npos);
	}

	TEST(LayoutTest, PipelineLayoutDeterministic) {
		const auto t0 = cameraTypes(false);
		const auto t1 = cameraTypes(true);
		Vector<InterfaceEntry> s0 {
			entry("a", TypeRef { 1u }, BindMode::eBind, BindClass::eUniformBuffer),
			entry("b", TypeRef { 1u }, BindMode::eBind, BindClass::eStorageBuffer),
			entry("c", TypeRef { 1u }, BindMode::eBind, BindClass::eStorageBuffer),
		};
		const Vector<InterfaceEntry> s1 {
			entry("c", TypeRef { 2u }, BindMode::eBind, BindClass::eStorageBuffer),
			entry("d", TypeRef { 2u }, BindMode::eBind, BindClass::eUniformBuffer),
		};
		const std::array types { t0, t1 };

		const std::array first { s0, s1 };
		const auto one = assignPipelineLayout(first, types, {});
		std::ranges::reverse(s0);
		const std::array second { s0, s1 };
		const auto two = assignPipelineLayout(second, types, {});
		ASSERT_TRUE(one.has_value() && two.has_value());
		EXPECT_EQ(*one, *two);
	}

	TEST(LayoutTest, PipelineSpecConstantsNumberedOnce) {
		const auto types = cameraTypes(false);
		const auto constant = [](StringView name_, StringView id_, u32 type_) {
			ConstantDecl decl {};
			decl.name = String(name_);
			decl.type = TypeRef { type_ };
			decl.specId = SomeVal<String>(id_);
			return decl;
		};
		const Vector<ConstantDecl> s0 { constant("x", "a", 0u), constant("z", "c", 0u) };
		const Vector<ConstantDecl> s1 { constant("y", "b", 0u), constant("z", "c", 0u) };
		const std::array constants { s0, s1 };
		const std::array tables { types, types };
		const auto res = assignPipelineSpecConstants(constants, tables);
		ASSERT_TRUE(res.has_value());
		EXPECT_EQ((*res)[0], (Vector<SpecConstant> { { "a", 0u }, { "c", 2u } }));
		EXPECT_EQ((*res)[1], (Vector<SpecConstant> { { "b", 1u }, { "c", 2u } }));

		const Vector<ConstantDecl> bad { constant("z", "c", 1u) };
		const std::array clash { s0, bad };
		const auto err = assignPipelineSpecConstants(clash, tables);
		ASSERT_FALSE(err.has_value());
		expectWording(err.error().front());
		EXPECT_NE(err.error().front().message().find("stage 0"), String::npos);
		expectWording(err.error().front());
		EXPECT_NE(err.error().front().message().find("stage 1"), String::npos);
	}

	TEST(LayoutTest, Std140StridesAndOffsets) {
		Vector<TypeDesc> types {
			TypeDesc {},
			TypeDesc { .kind = TypeKind::eVector, .n = 3uL },
			TypeDesc { .kind = TypeKind::eArray, .element = TypeRef { 0u }, .count = 4uL },
			TypeDesc { .kind = TypeKind::eMatrix, .n = 3uL, .m = 3uL },
			TypeDesc { .kind = TypeKind::eMatrix, .n = 2uL, .m = 2uL },
			TypeDesc { .kind = TypeKind::eVector, .n = 2uL },
			TypeDesc { .kind = TypeKind::eArray, .element = TypeRef { 5u }, .count = 2uL },
		};
		types.emplace_back(
			TypeDesc {
				.kind = TypeKind::eStruct,
				.name = "S",
				.fields = { FieldDesc { "a", TypeRef { 0u } }, FieldDesc { "b", TypeRef { 1u } }, FieldDesc { "c", TypeRef { 2u } } }
			}
		);

		EXPECT_EQ(std140Offsets(types, TypeRef { 7u }), (Vector<u32> { 0u, 16u, 32u }));
		EXPECT_EQ(std430Offsets(types, TypeRef { 7u }), (Vector<u32> { 0u, 16u, 28u }));
		EXPECT_TRUE(std140Offsets(types, TypeRef { 0u }).empty());

		EXPECT_EQ(arrayStride(types, TypeRef { 2u }, true), 16uL);
		EXPECT_EQ(arrayStride(types, TypeRef { 2u }, false), 4uL);
		EXPECT_EQ(arrayStride(types, TypeRef { 6u }, true), 16uL);
		EXPECT_EQ(arrayStride(types, TypeRef { 6u }, false), 8uL);
		EXPECT_EQ(arrayStride(types, TypeRef { 0u }, true), 0uL);

		EXPECT_EQ(matrixStride(types, TypeRef { 3u }, true), 16uL);
		EXPECT_EQ(matrixStride(types, TypeRef { 3u }, false), 16uL);
		EXPECT_EQ(matrixStride(types, TypeRef { 4u }, true), 16uL);
		EXPECT_EQ(matrixStride(types, TypeRef { 4u }, false), 8uL);
		EXPECT_EQ(matrixStride(types, TypeRef { 1u }, false), 0uL);
	}

	TEST(InterfaceTest, DescribesWorkgroupSizeAndSpecIds) {
		const auto compute = resolved(
			"@spec (id = \"b\") const B: u32 = 2u;\n"
			"@spec (id = \"a\") const A: u32 = 1u;\n"
			"@compute (local_size = [8, 4, 2])\nfn main() {}\n",
			EntryKind::eCompute,
			{}
		);
		const auto desc = describeInterface(compute);
		EXPECT_EQ(desc.stage, EntryKind::eCompute);
		EXPECT_EQ(desc.workgroupSize, (std::array<u32, 3> { 8uL, 4uL, 2uL }));
		EXPECT_EQ(desc.specConstantIds, (Vector<String> { "b", "a" }));

		const auto fragment = describeInterface(resolved("fn main() {}\n", EntryKind::eFragment, {}));
		EXPECT_EQ(fragment.workgroupSize, (std::array<u32, 3> { 1uL, 1uL, 1uL }));
		EXPECT_TRUE(fragment.specConstantIds.empty());
	}

	TEST(InterfaceTest, ReadonlyStorageBufferHasReadOnlyAccess) {
		const auto mod = resolved(
			"@input (mode = bind, id = \"cfg\", class = uniform) block cfg { f32 s; };\n"
			"@input (mode = bind, id = \"i\", class = storage, access = read) block i { f32 y; };\n"
			"@output (mode = bind, id = \"o\", class = storage) block o { f32 x; };\n"
			"@compute (local_size = [1, 1, 1])\nfn main() { o.x = i.y * cfg.s; }\n",
			EntryKind::eCompute,
			{}
		);
		const auto entries = computeInterface(mod);
		const auto accessOf = [&](StringView id_) {
			const auto it = std::ranges::find(entries, id_, &InterfaceEntry::id);
			return it != entries.end() ? it->access : StorageAccess::eNone;
		};
		EXPECT_EQ(accessOf("i"), StorageAccess::eReadOnly);
		// an unqualified output storage buffer stays writable, as the emitter leaves it
		EXPECT_EQ(accessOf("o"), StorageAccess::eReadWrite);
		EXPECT_EQ(accessOf("cfg"), StorageAccess::eNone);
	}

	TEST(InterfaceTest, UnqualifiedStorageImageIsReadOnly) {
		const auto mod = resolved(
			"@input (mode = bind, id = \"src\", class = image) image2d<rgba16f> src;\n"
			"@input (mode = bind, id = \"dst\", class = image, access = write) image2d<rgba16f> dst;\n"
			"@compute (local_size = [1, 1, 1])\nfn main() { image_store(dst, s32vec2(0, 0), image_load(src, s32vec2(0, 0))); }\n",
			EntryKind::eCompute,
			{}
		);
		const auto entries = computeInterface(mod);
		ASSERT_EQ(entries.size(), 2uz);
		const auto src = std::ranges::find(entries, StringView { "src" }, &InterfaceEntry::id);
		const auto dst = std::ranges::find(entries, StringView { "dst" }, &InterfaceEntry::id);
		ASSERT_NE(src, entries.end());
		ASSERT_NE(dst, entries.end());
		EXPECT_EQ(src->access, StorageAccess::eReadOnly);
		EXPECT_EQ(dst->access, StorageAccess::eWriteOnly);

		auto other = *src;
		other.access = StorageAccess::eReadWrite;
		EXPECT_FALSE(other == *src);
	}

	/* regression pin: Task 3 already passes this through the interface, the slot count must stay intact */
	TEST(InterfaceTest, DescriptorArrayEntryCarriesCount) {
		const auto four = computeInterface(parse(textureDecl("a", "texture2d[4]")));
		const auto runtime = computeInterface(parse(textureDecl("a", "texture2d[]")));
		const auto eight = computeInterface(parse(textureDecl("a", "texture2d[8]")));
		ASSERT_EQ(four.size(), 1uz);
		ASSERT_EQ(runtime.size(), 1uz);
		ASSERT_EQ(eight.size(), 1uz);
		EXPECT_EQ(four[0].typeName, "texture2d[4]");
		EXPECT_EQ(runtime[0].typeName, "texture2d[]");
		EXPECT_NE(four[0], eight[0]);
		EXPECT_NE(four[0], runtime[0]);
	}
}
