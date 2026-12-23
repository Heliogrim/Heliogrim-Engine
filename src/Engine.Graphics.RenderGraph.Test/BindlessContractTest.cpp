#include "pch.h"

/**/

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;

using namespace hg;
using namespace hg::engine::render::graph;

namespace ir = hg::engine::accel::lang::ir;

namespace RenderGraph {
	namespace {
		struct NoBody {};

		/** One effect whose only interface entry is the bindless texture table. */
		class BindlessInterfaces final :
			public InterfaceSource {
		public:
			Vector<String> materials;

		public:
			Result<Vector<ir::InterfaceDesc>, engine::diag::Diagnostic> interfacesOf(EffectRef, ref<const Specialisation>) override {
				auto desc = ir::InterfaceDesc {};
				desc.entries.push_back(
					ir::InterfaceEntry { .id = "bindless.texture2d", .mode = ir::BindMode::eBind, .cls = ir::BindClass::eTexture }
				);
				return Expected<Vector<ir::InterfaceDesc>> { Vector<ir::InterfaceDesc> { std::move(desc) } };
			}

			Vector<String> materialBindingIds(EffectRef) override {
				return materials;
			}
		};

		EffectRef bindlessEffect();
		ImageDesc colour();
		ResourceHandle importBindless(ref<BlockBuilder> builder_, const ResourceKind elements_ = ResourceKind::eImage);
		ExpandedGraph graphOf(ref<const Declaration> decl_);
		void expectWithoutSet(ref<const Declaration> decl_, ref<BindlessInterfaces> source_);
	}

	TEST(BindlessContract, RejectsBindlessUseWithoutSetRead) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		builder.pass<NoBody>("shade").effect(bindlessEffect());

		auto source = BindlessInterfaces {};
		auto graph = graphOf(decl);
		const auto diags = bind(graph, source);

		ASSERT_EQ(diags.size(), 1uz);
		ASSERT_NE(diags[0].code(), nullptr);
		EXPECT_EQ(diags[0].code()->key, "bindless-without-set");
		const auto message = std::format("{}", diags[0].message());
		EXPECT_NE(message.find("'shade'"), std::string::npos);
		EXPECT_NE(message.find("'bindless.texture2d'"), std::string::npos);
	}

	TEST(BindlessContract, RejectsNearMissSetReads) {
		for (const auto& [elements, access] : {
			std::pair { ResourceKind::eBuffer, Access::eSampled },
			std::pair { ResourceKind::eImage, Access::eStorageRead }
		}) {
			auto decl = Declaration {};
			auto builder = BlockBuilder { decl };
			const auto set = importBindless(builder, elements);
			builder.pass<NoBody>("shade").effect(bindlessEffect()).reads(set, access);

			auto source = BindlessInterfaces {};
			expectWithoutSet(decl, source);
		}
	}

	TEST(BindlessContract, RejectsMaterialBindlessIdWithoutSetRead) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		builder.pass<NoBody>("shade").effect(bindlessEffect());

		auto source = BindlessInterfaces {};
		source.materials.emplace_back("bindless.texture2d");
		expectWithoutSet(decl, source);
	}

	TEST(BindlessContract, AcceptsBindlessUseWithSetRead) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto set = importBindless(builder);
		builder.pass<NoBody>("shade").effect(bindlessEffect()).reads(set, Access::eSampled);

		auto source = BindlessInterfaces {};
		auto graph = graphOf(decl);
		EXPECT_TRUE(bind(graph, source).empty());
		ASSERT_EQ(graph.declaration.passes.size(), 1uz);
		EXPECT_TRUE(graph.declaration.passes[0].resolved.empty());
	}

	TEST(BindlessContract, SetReadYieldsNoBarrier) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto set = importBindless(builder);
		const auto target = builder.resource("target", colour(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("cull").kind(PassKind::eCompute).reads(set, Access::eSampled);
		builder.pass<NoBody>("shade").reads(set, Access::eSampled).writes(target, Access::eColorWrite);

		const auto graph = graphOf(decl);
		EXPECT_TRUE(decl.diagnostics.empty());
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 2uz);
		const auto names = [&](const auto& barrier_) { return barrier_.view.handle == set; };
		for (const auto pass : { 0uz, 1uz }) {
			EXPECT_TRUE(std::ranges::none_of(barriers.beforePass[pass].images, names));
			EXPECT_TRUE(std::ranges::none_of(barriers.beforePass[pass].buffers, names));
		}
	}

	/**/

	namespace {
		EffectRef bindlessEffect() {
			return make_smr<const engine::accel::AccelerationEffect>(
				new engine::accel::AccelerationEffect { Guid {}, String { "bindless" }, Vector<smr<engine::accel::Stage>> {} }
			);
		}

		ImageDesc colour() {
			return ImageDesc {
				.format = vk::Format::eR8G8B8A8Unorm,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F },
				.layers = 1,
				.mips = 1,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = None
			};
		}

		ResourceHandle importBindless(ref<BlockBuilder> builder_, const ResourceKind elements_) {
			return builder_.import(
				"bindless",
				SetDesc { .name = "bindless", .elements = elements_ },
				RestingState { .layout = vk::ImageLayout::eUndefined, .access = Access::eSampled }
			);
		}

		ExpandedGraph graphOf(ref<const Declaration> decl_) {
			auto graph = ExpandedGraph {};
			graph.declaration = decl_;
			graph.live.assign(decl_.passes.size(), true);
			return graph;
		}

		void expectWithoutSet(ref<const Declaration> decl_, ref<BindlessInterfaces> source_) {
			auto graph = graphOf(decl_);
			const auto diags = bind(graph, source_);

			ASSERT_EQ(diags.size(), 1uz);
			ASSERT_NE(diags[0].code(), nullptr);
			EXPECT_EQ(diags[0].code()->key, "bindless-without-set");
		}
	}
}
