#include "pch.h"

/**/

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

		/** The blocks here declare no effects, so the source is never asked. */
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

		bool hasCode(ref<const Vector<engine::diag::Diagnostic>> diags_, StringView key_) {
			return std::ranges::any_of(diags_, [&](const auto& d_) { return d_.code() != nullptr && d_.code()->key == key_; });
		}

		class SceneBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "scene";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto color = builder_.resource("sceneColor", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("shade").writes(color, Access::eColorWrite);
				builder_.slot(slot("lighting")).contributes(color);
			}
		};

		/** Two diverge branches read one image in different layouts: RG0005. */
		class ConflictBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "conflict";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("conflict"));
				const auto color = builder_.resource("conflictColor", makeImage(), Lifetime::eTransient);
				builder_.pass<NoBody>("draw").writes(color, Access::eColorWrite);
				builder_.diverge("split", 2u)
					.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("left").reads(color, Access::eSampled); })
					.branch(
						1u,
						[&](ref<GroupBuilder> group_) {
							group_.pass<NoBody>("right").kind(PassKind::eCompute).reads(color, Access::eStorageRead);
						}
					);
				builder_.slot(slot("lighting")).contributes(color);
			}
		};

		struct Fixture {
			BlockRegistry registry {};
			Shape shape { "forward", { slot("lighting") } };
			NoInterfaces source {};
			GraphCompiler compiler {};

			Fixture() {
				EXPECT_TRUE(registry.add(make_uptr<SceneBlock>()).has_value());
				EXPECT_TRUE(registry.add(make_uptr<ConflictBlock>()).has_value());
			}

			auto compile(FeatureSet features_, Settings settings_ = Settings {}) {
				return compiler.compile(shape, registry, features_, settings_, source);
			}
		};
	}

	TEST(Demand, SameKeyHitsCache) {
		auto fx = Fixture {};
		const auto first = fx.compile({ feature("sceneView") });
		const auto second = fx.compile({ feature("sceneView") });
		ASSERT_TRUE(first.has_value());
		ASSERT_TRUE(second.has_value());
		EXPECT_EQ((*first)->key(), (*second)->key());

		auto cache = CompileCache {};
		EXPECT_EQ(cache.find((*first)->key()).get(), nullptr);
		cache.insert(*first);
		EXPECT_EQ(cache.find((*second)->key()).get(), first->get());
		EXPECT_FALSE((*first)->passes().empty());
	}

	TEST(Demand, SettingsChangeChangesKey) {
		auto fx = Fixture {};
		const auto low = fx.compile({ feature("sceneView") }, Settings { .hash = 1uLL });
		const auto high = fx.compile({ feature("sceneView") }, Settings { .hash = 2uLL });
		ASSERT_TRUE(low.has_value());
		ASSERT_TRUE(high.has_value());
		EXPECT_NE((*low)->key(), (*high)->key());
		EXPECT_EQ((*low)->key().shape, (*high)->key().shape);
		EXPECT_EQ((*low)->key().features, (*high)->key().features);

		auto cache = CompileCache {};
		cache.insert(*low);
		EXPECT_EQ(cache.find((*high)->key()).get(), nullptr);
	}

	TEST(Demand, FeatureLeavingStaysUntilThreshold) {
		auto demand = Demand { GraphPolicy {} };
		const auto fog = feature("volumetricFog");
		demand.observe({ feature("sceneView"), fog }, 0uLL);
		EXPECT_TRUE(demand.shapeChangeDue());

		auto changes = 0u;
		for (u64 frame = 1uLL; frame < 240uLL; ++frame) {
			demand.observe({ feature("sceneView") }, frame);
			changes += demand.shapeChangeDue() ? 1u : 0u;
			ASSERT_TRUE(std::ranges::contains(demand.effective(), fog)) << "frame " << frame;
		}

		EXPECT_EQ(changes, 0u);

		demand.observe({ feature("sceneView") }, 240uLL);
		EXPECT_FALSE(std::ranges::contains(demand.effective(), fog));
		EXPECT_TRUE(demand.shapeChangeDue());

		demand.observe({ feature("sceneView") }, 241uLL);
		EXPECT_FALSE(demand.shapeChangeDue());
	}

	TEST(Demand, BackwardsFrameCountsAsZeroElapsed) {
		auto demand = Demand { GraphPolicy {} };
		const auto fog = feature("volumetricFog");
		demand.observe({ feature("sceneView"), fog }, 1000uLL);

		demand.observe({ feature("sceneView") }, 0uLL);

		EXPECT_TRUE(std::ranges::contains(demand.effective(), fog));
	}

	TEST(Demand, FeatureReturningBeforeThresholdCostsNothing) {
		auto demand = Demand { GraphPolicy {} };
		const auto fog = feature("volumetricFog");
		demand.observe({ fog, feature("sceneView") }, 0uLL);
		const auto before = demand.effective();

		auto changes = 0u;
		for (u64 frame = 1uLL; frame < 400uLL; ++frame) {
			// Absent for 1..200, back at 201: never unused for the full delay.
			if (frame <= 200uLL) {
				demand.observe({ feature("sceneView") }, frame);

			} else {
				demand.observe({ feature("sceneView"), fog }, frame);
			}

			changes += demand.shapeChangeDue() ? 1u : 0u;
		}

		EXPECT_EQ(changes, 0u);
		EXPECT_EQ(demand.effective(), before);
	}

	TEST(Demand, FailedCompileKeepsPrevious) {
		auto fx = Fixture {};
		// Same key twice: the first compile is valid, the second (a registry missing the provider) fails.
		auto broken = BlockRegistry {};
		const auto features = FeatureSet { feature("sceneView") };
		const auto first = fx.compiler.compile(fx.shape, fx.registry, features, Settings {}, fx.source);
		ASSERT_TRUE(first.has_value());
		auto cache = CompileCache {};
		cache.insert(*first);

		const auto failed = fx.compiler.compile(fx.shape, broken, features, Settings {}, fx.source);
		ASSERT_FALSE(failed.has_value());
		EXPECT_TRUE(hasCode(failed.error(), "missing-provider"));
		EXPECT_EQ(keyOf(fx.shape, features, Settings {}), (*first)->key());
		EXPECT_EQ(cache.find((*first)->key()).get(), first->get());
	}

	TEST(Demand, FindKeepsGraphAliveAcrossReinsert) {
		auto fx = Fixture {};
		auto cache = CompileCache {};
		auto first = fx.compile({ feature("sceneView") });
		ASSERT_TRUE(first.has_value());
		const auto* const raw = first->get();
		cache.insert(std::move(*first));

		const auto held = cache.find(keyOf(fx.shape, { feature("sceneView") }, Settings {}));
		ASSERT_EQ(held.get(), raw);

		auto second = fx.compile({ feature("sceneView") });
		ASSERT_TRUE(second.has_value());
		ASSERT_NE(second->get(), raw);
		EXPECT_EQ(cache.insert(std::move(*second)).get(), raw);
		EXPECT_EQ(cache.find(held->key()).get(), raw);
		EXPECT_FALSE(held->passes().empty());
	}

	TEST(Demand, DiagnosedGraphIsNotCompiled) {
		auto fx = Fixture {};
		const auto result = fx.compile({ feature("conflict") });
		ASSERT_FALSE(result.has_value());
		EXPECT_TRUE(hasCode(result.error(), "diverge-access-conflict"));
	}
}
