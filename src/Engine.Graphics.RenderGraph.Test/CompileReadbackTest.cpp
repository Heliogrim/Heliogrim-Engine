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

		/** No interfaces: the blocks below bind through declared accesses only. */
		class NoInterfaces final :
			public InterfaceSource {
		public:
			Result<Vector<ir::InterfaceDesc>, engine::diag::Diagnostic> interfacesOf(EffectRef, ref<const Specialisation>) override {
				return Expected<Vector<ir::InterfaceDesc>> { Vector<ir::InterfaceDesc> {} };
			}

			Vector<String> materialBindingIds(EffectRef) override {
				return {};
			}
		};

		class FnBlock final :
			public EffectBlock {
		public:
			explicit FnBlock(const std::function<void(ref<BlockBuilder>)> declare_) :
				_declare(std::move(declare_)) {}

		private:
			std::function<void(ref<BlockBuilder>)> _declare;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "readbackBlock";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				_declare(builder_);
			}
		};

		ImageDesc makeImage() {
			return ImageDesc {
				.format = vk::Format::eR16G16B16A16Sfloat,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F },
				.layers = 1,
				.mips = 1,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = None
			};
		}

		auto compileBlock(const bool withReadback_, const bool image_, const Lifetime lifetime_ = Lifetime::eTransient) {
			auto registry = BlockRegistry {};
			const auto added = registry.add(
				make_uptr<FnBlock>([=](ref<BlockBuilder> builder_) {
					if (image_) {
						const auto color = builder_.resource("color", makeImage(), lifetime_, Unwritten::eClear);
						builder_.pass<NoBody>("draw").kind(PassKind::eGraphics).writes(color, Access::eColorWrite);
						if (withReadback_) {
							[[maybe_unused]] const auto handle = builder_.readback(color);
						}
					} else {
						const auto persistent = lifetime_ == Lifetime::ePersistent;
						const auto counters = builder_.resource(
							"counters",
							BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = 64, .stride = 0, .countName = "", .capacity = 0, .growth = 1.F } },
							lifetime_,
							persistent ? Unwritten::eKeepLast : Unwritten::eError,
							persistent ? Opt<RestingState> { RestingState { .layout = vk::ImageLayout::eUndefined, .access = Access::eStorageRead } } : None
						);
						builder_.pass<NoBody>("fill").kind(PassKind::eCompute).writes(counters, Access::eStorageWrite);
						if (withReadback_) {
							[[maybe_unused]] const auto handle = builder_.readback(counters);
						}
					}
				})
			);
			EXPECT_TRUE(added.has_value());
			const auto shape = Shape { "forward", {} };
			auto source = NoInterfaces {};
			auto compiler = GraphCompiler {};
			auto result = compiler.compile(shape, registry, FeatureSet { feature("sceneView") }, Settings {}, source);
			return result;
		}

		bool touchesHost(ref<const BarrierSet> set_) {
			const auto host = vk::PipelineStageFlagBits2::eHost;
			return std::ranges::any_of(set_.buffers, [&](const auto& b_) { return static_cast<bool>((b_.srcStage | b_.dstStage) & host); }) ||
				std::ranges::any_of(set_.images, [&](const auto& b_) { return static_cast<bool>((b_.srcStage | b_.dstStage) & host); });
		}
	}

	TEST(CompileReadback, AddsOneCopyAndAFrameEndHostBarrier) {
		const auto compiledResult = compileBlock(true, false);
		ASSERT_TRUE(compiledResult.has_value());
		const auto& compiled = *compiledResult;

		ASSERT_EQ(compiled->readbacks().size(), 1uLL);
		const auto& readback = compiled->readbacks()[0];
		ASSERT_LT(readback.position, compiled->passes().size());
		EXPECT_EQ(compiled->graph().declaration.passes[compiled->passes()[readback.position].index].name, "counters::readback");
		EXPECT_EQ(readback.name, "counters");

		const auto fill = std::ranges::find_if(compiled->passes(), [&](const auto& p_) {
			return compiled->graph().declaration.passes[p_.index].name == "fill";
		});
		ASSERT_NE(fill, compiled->passes().end());
		EXPECT_GT(readback.position, static_cast<u32>(fill - compiled->passes().begin()));

		const auto& buffers = compiled->barriers().frameEnd.buffers;
		ASSERT_EQ(buffers.size(), 1uLL);
		EXPECT_EQ(buffers[0].view.handle, readback.target);
		EXPECT_EQ(buffers[0].srcStage, vk::PipelineStageFlagBits2::eAllTransfer);
		EXPECT_EQ(buffers[0].srcAccess, vk::AccessFlags2 { vk::AccessFlagBits2::eTransferWrite });
		EXPECT_EQ(buffers[0].dstStage, vk::PipelineStageFlags2 { vk::PipelineStageFlagBits2::eHost });
		EXPECT_EQ(buffers[0].dstAccess, vk::AccessFlags2 { vk::AccessFlagBits2::eHostRead });
	}

	TEST(CompileReadback, ImageReadbackTransitionsSourceToTransferSrc) {
		const auto compiledResult = compileBlock(true, true);
		ASSERT_TRUE(compiledResult.has_value());
		const auto& compiled = *compiledResult;

		ASSERT_EQ(compiled->readbacks().size(), 1uLL);
		const auto& readback = compiled->readbacks()[0];
		const auto& before = compiled->barriers().beforePass[readback.position].images;
		const auto found = std::ranges::find_if(before, [&](const auto& b_) { return b_.view.handle == readback.source.handle; });
		ASSERT_NE(found, before.end());
		EXPECT_EQ(found->newLayout, vk::ImageLayout::eTransferSrcOptimal);
	}

	TEST(CompileReadback, CopyPassSurvivesPrune) {
		const auto compiledResult = compileBlock(true, false);
		ASSERT_TRUE(compiledResult.has_value());
		const auto& compiled = *compiledResult;

		EXPECT_EQ(compiled->passes().size(), 2uLL);
	}

	TEST(CompileReadback, GraphWithoutReadbackHasNoHostStage) {
		const auto withResult = compileBlock(true, false, Lifetime::ePersistent);
		ASSERT_TRUE(withResult.has_value());
		const auto& with = *withResult;
		const auto withoutResult = compileBlock(false, false, Lifetime::ePersistent);
		ASSERT_TRUE(withoutResult.has_value());
		const auto& without = *withoutResult;

		EXPECT_TRUE(touchesHost(with->barriers().frameEnd));
		EXPECT_TRUE(without->readbacks().empty());
		EXPECT_EQ(without->passes().size() + 1uLL, with->passes().size());
		EXPECT_FALSE(touchesHost(without->barriers().frameEnd));
		for (const auto& set : without->barriers().beforePass) {
			EXPECT_FALSE(touchesHost(set));
		}
	}
}
