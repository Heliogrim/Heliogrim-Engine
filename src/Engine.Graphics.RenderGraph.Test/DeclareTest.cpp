#include "pch.h"

/**/

import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;

using namespace hg;
using namespace hg::engine::render::graph;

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

		class ProvidingBlock final :
			public EffectBlock {
		public:
			ProvidingBlock(StringView name_, FeatureId provided_) :
				_name(name_),
				_provided(provided_) {}

		private:
			StringView _name;
			FeatureId _provided;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return _name;
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(_provided);
				builder_.requires_(feature("sceneView"));
			}
		};
	}

	TEST(Declare, BlockRecordsProvidedFeatures) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		ProvidingBlock { "ibl", feature("iblDiffuse") }.declare(builder);

		ASSERT_EQ(decl.provides.size(), 1uLL);
		EXPECT_EQ(decl.provides[0], feature("iblDiffuse"));
		ASSERT_EQ(decl.requires_.size(), 1uLL);
		EXPECT_EQ(decl.requires_[0], feature("sceneView"));
	}

	TEST(Declare, PassRecordsReadsWritesAndLocation) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto src = builder.resource("src", makeImage(), Lifetime::eTransient);
		const auto dst = builder.resource("dst", makeImage(), Lifetime::eTransient);

		// the pass below is declared on the next line
		const auto line = std::source_location::current().line() + 1u;
		builder.pass<NoBody>("copy").reads(src, Access::eSampled).writes(dst, Access::eColorWrite);

		ASSERT_EQ(decl.passes.size(), 1uLL);
		const auto& pass = decl.passes[0];
		EXPECT_EQ(pass.name, "copy");
		EXPECT_EQ(pass.where.line(), line);
		EXPECT_NE(pass.body, nullptr);
		ASSERT_EQ(pass.reads.size(), 1uLL);
		EXPECT_EQ(pass.reads[0].view.handle, src);
		EXPECT_EQ(pass.reads[0].version, (Version { src, 0 }));
		EXPECT_EQ(pass.reads[0].where.line(), line);
		ASSERT_EQ(pass.writes.size(), 1uLL);
		EXPECT_EQ(pass.writes[0].version, (Version { dst, 1 }));
		EXPECT_EQ(pass.writes[0].where.line(), line);
		EXPECT_TRUE(overlaps(pass.writes[0].view, whole(dst)));
	}

	TEST(Declare, HasPassSeesOnlyDeclaredNames) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };

		EXPECT_FALSE(builder.hasPass("copy"));

		(void)builder.pass<NoBody>("copy");
		EXPECT_TRUE(builder.hasPass("copy"));
		EXPECT_FALSE(builder.hasPass("other"));
	}

	TEST(Declare, RepeatUnrollsWithPingPong) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };

		builder.repeat(
			3,
			[](ref<GroupBuilder> group_, u32) {
				const auto depth = group_.pingPong("peel::depth", makeImage());
				group_.pass<NoBody>("peel").reads(depth.read, Access::eSampled).writes(depth.write, Access::eDepthWrite);
			}
		);

		ASSERT_EQ(decl.passes.size(), 3uLL);
		EXPECT_EQ(decl.resources.size(), 2uLL);
		for (u32 i = 0; i < 3; ++i) {
			EXPECT_EQ(decl.passes[i].name, std::format("peel#{}", i));
		}

		EXPECT_NE(decl.passes[0].writes[0].view.handle, decl.passes[1].writes[0].view.handle);
		for (u32 i = 1; i < 3; ++i) {
			EXPECT_EQ(decl.passes[i].reads[0].view.handle, decl.passes[i - 1].writes[0].view.handle);
			EXPECT_EQ(decl.passes[i].reads[0].version, decl.passes[i - 1].writes[0].version);
		}
	}

	TEST(Declare, RegistryRejectsTwoProvidersOfOneFeature) {
		auto registry = BlockRegistry {};
		const auto diffuse = feature("iblDiffuse");

		EXPECT_TRUE(registry.add(make_uptr<ProvidingBlock>("first", diffuse)).has_value());
		const auto second = registry.add(make_uptr<ProvidingBlock>("second", diffuse));

		ASSERT_FALSE(second.has_value());
		EXPECT_FALSE(second.error().empty());
		ASSERT_NE(registry.provider(diffuse).get(), nullptr);
		EXPECT_EQ(registry.provider(diffuse)->name(), "first");
		EXPECT_EQ(registry.provider(feature("unknown")).get(), nullptr);
	}

	TEST(Declare, WritesReturnSuccessiveVersions) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("scene::color", makeImage(), Lifetime::eTransient);

		const auto first = Version { builder.pass<NoBody>("sky").writes(color, Access::eColorWrite) };
		const auto second = Version { builder.pass<NoBody>("opaque").writes(color, Access::eColorWrite) };
		const auto third = Version { builder.pass<NoBody>("fog").writes(color, Access::eColorWrite) };
		// Declared after the third writer, but bound to version 2, so it orders between writers 2 and 3.
		builder.pass<NoBody>("probe").reads(second, Access::eSampled);

		EXPECT_EQ(first.n, 1u);
		EXPECT_EQ(second.n, 2u);
		EXPECT_EQ(third.n, 3u);

		const auto& probe = decl.passes[3];
		ASSERT_EQ(probe.reads.size(), 1uLL);
		const auto read = probe.reads[0].version;
		EXPECT_EQ(read.handle, color);
		EXPECT_EQ(read, decl.passes[1].writes[0].version);
		EXPECT_GE(read.n, decl.passes[1].writes[0].version.n);
		EXPECT_LT(read.n, decl.passes[2].writes[0].version.n);
	}

	TEST(Declare, PreviousOnTransientIsRejected) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto transient = builder.resource("t", makeImage(), Lifetime::eTransient);
		const auto history = builder.resource("hzb", makeImage(), Lifetime::eHistory);

		std::ignore = builder.previous(transient);
		EXPECT_EQ(decl.diagnostics.size(), 1uLL);

		const auto last = builder.previous(history);
		EXPECT_EQ(decl.diagnostics.size(), 1uLL);
		EXPECT_EQ(last, (Version { history, 0 }));
	}

	TEST(Declare, PreviousOnNonHistoryCarriesItsCode) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto transient = builder.resource("t", makeImage(), Lifetime::eTransient);

		std::ignore = builder.previous(transient);

		ASSERT_EQ(decl.diagnostics.size(), 1uLL);
		ASSERT_NE(decl.diagnostics[0].code(), nullptr);
		EXPECT_EQ(decl.diagnostics[0].code()->key, "previous-not-history");
	}

	TEST(Declare, DuplicateProviderCarriesItsCode) {
		auto registry = BlockRegistry {};
		const auto diffuse = feature("iblDiffuse");
		ASSERT_TRUE(registry.add(make_uptr<ProvidingBlock>("first", diffuse)).has_value());

		const auto second = registry.add(make_uptr<ProvidingBlock>("second", diffuse));

		ASSERT_FALSE(second.has_value());
		ASSERT_NE(second.error().code(), nullptr);
		EXPECT_EQ(second.error().code()->key, "duplicate-provider");
	}

	TEST(Declare, TransientOutputOfSkippedPassCarriesItsCode) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto transient = builder.resource("t", makeImage(), Lifetime::eTransient);

		builder.pass<NoBody>("bad").writes(transient, Access::eColorWrite).pass().runs(RunPolicy::eOnceUntilInvalidated);

		ASSERT_EQ(decl.diagnostics.size(), 1uLL);
		ASSERT_NE(decl.diagnostics[0].code(), nullptr);
		EXPECT_EQ(decl.diagnostics[0].code()->key, "run-policy-transient-output");
	}

	TEST(Declare, OnChangeOutputMustBePersistent) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto history = builder.resource("h", makeImage(), Lifetime::eHistory);

		builder.pass<NoBody>("bad").writes(history, Access::eColorWrite).pass().runs(RunPolicy::eOnChange);

		ASSERT_EQ(decl.diagnostics.size(), 1uLL);
		EXPECT_EQ(decl.diagnostics[0].code()->key, "run-policy-needs-persistent-output");
	}

	namespace {
		bool validates(ref<const Declaration> decl_, const StringView key_) {
			auto graph = ExpandedGraph {};
			graph.declaration = decl_;
			graph.live.assign(decl_.passes.size(), true);
			return std::ranges::any_of(validate(graph), [&](const auto& d_) { return d_.code() != nullptr && d_.code()->key == key_; });
		}
	}

	TEST(Declare, SkippingPassWithoutPersistentWriteIsRejected) {
		for (const auto policy : { RunPolicy::eOnceUntilInvalidated, RunPolicy::eOnChange }) {
			auto decl = Declaration {};
			auto builder = BlockBuilder { decl };
			const auto trigger = builder.resource("trig", makeImage(), Lifetime::eImported);
			builder.pass<NoBody>("bare").runs(policy, trigger);
			EXPECT_TRUE(validates(decl, "run-policy-needs-persistent-output"));
		}
	}

	TEST(Declare, OnChangeNeedsImportedTrigger) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto lut = builder.resource("lut", makeImage(), Lifetime::ePersistent);
		builder.pass<NoBody>("none").writes(lut, Access::eColorWrite).pass().runs(RunPolicy::eOnChange);
		EXPECT_TRUE(validates(decl, "on-change-needs-imported-trigger"));

		auto wrong = Declaration {};
		auto wrongBuilder = BlockBuilder { wrong };
		const auto persistent = wrongBuilder.resource("p", makeImage(), Lifetime::ePersistent);
		wrongBuilder.pass<NoBody>("notImported").writes(persistent, Access::eColorWrite).pass().runs(RunPolicy::eOnChange, persistent);
		EXPECT_TRUE(validates(wrong, "on-change-needs-imported-trigger"));
	}

	TEST(Declare, RunPolicyOnTransientOutputIsRejected) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto transient = builder.resource("t", makeImage(), Lifetime::eTransient);
		const auto lut = builder.resource("lut", makeImage(), Lifetime::ePersistent);

		builder.pass<NoBody>("bad").writes(transient, Access::eColorWrite).pass().runs(RunPolicy::eOnceUntilInvalidated);
		EXPECT_EQ(decl.diagnostics.size(), 1uLL);

		builder.pass<NoBody>("good").runs(RunPolicy::eOnceUntilInvalidated).writes(lut, Access::eColorWrite);
		EXPECT_EQ(decl.diagnostics.size(), 1uLL);
		EXPECT_EQ(decl.passes[1].runs, RunPolicy::eOnceUntilInvalidated);
	}

	TEST(Declare, NestedSwitchRecordsParentScope) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		builder.switch_("quality", 2).branch(
			1,
			[](ref<GroupBuilder> outer_) {
				outer_.switch_("msaa", 2).branch(0, [](ref<GroupBuilder> inner_) { std::ignore = inner_.pass<NoBody>("resolve"); });
			}
		);

		ASSERT_EQ(decl.branchings.size(), 2uLL);
		EXPECT_FALSE(decl.branchings[0].scope.has_value());
		ASSERT_TRUE(decl.branchings[1].scope.has_value());
		EXPECT_EQ(decl.branchings[1].scope->branching, 0u);
		EXPECT_EQ(decl.branchings[1].scope->branch, 1u);
		ASSERT_EQ(decl.passes.size(), 1uLL);
		EXPECT_EQ(decl.passes[0].scope->branching, 1u);
		EXPECT_EQ(decl.passes[0].scope->branch, 0u);
	}

	TEST(Declare, ReadAfterOwnWriteBindsPriorVersion) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", makeImage(), Lifetime::eTransient);
		std::ignore = builder.pass<NoBody>("clear").writes(color, Access::eColorWrite);

		builder.pass<NoBody>("blend").writes(color, Access::eColorWrite).pass().reads(color, Access::eSampled);

		const auto& blend = decl.passes[1];
		EXPECT_EQ(blend.writes[0].version, (Version { color, 2 }));
		EXPECT_EQ(blend.reads[0].version, (Version { color, 1 }));
	}

	TEST(Declare, SlotOutlivesItsSourceString) {
		auto id = SlotId {}; {
			auto temporary = String { "gbuffer" };
			id = slot(temporary);
		}

		EXPECT_EQ(id.name, "gbuffer");
		EXPECT_EQ(slot("gbuffer"), id);
	}

	TEST(Declare, PingPongInsideBranchAlternatesAcrossRepeat) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };

		builder.repeat(
			3,
			[](ref<GroupBuilder> group_, u32) {
				group_.switch_("mode", 1).branch(
					0,
					[](ref<GroupBuilder> branch_) {
						const auto depth = branch_.pingPong("peel::depth", makeImage());
						branch_.pass<NoBody>("peel").reads(depth.read, Access::eSampled).writes(depth.write, Access::eDepthWrite);
					}
				);
			}
		);

		ASSERT_EQ(decl.passes.size(), 3uLL);
		EXPECT_EQ(decl.resources.size(), 2uLL);
		for (u32 i = 1; i < 3; ++i) {
			EXPECT_EQ(decl.passes[i].reads[0].view.handle, decl.passes[i - 1].writes[0].view.handle);
		}

		EXPECT_NE(decl.passes[0].writes[0].view.handle, decl.passes[1].writes[0].view.handle);
	}

	TEST(Declare, PingPongPairsOfNestedRepeatsNeverShareNames) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };

		builder.repeat(
			2,
			[](ref<GroupBuilder> outer_, u32) {
				outer_.repeat(2, [](ref<GroupBuilder> inner_, u32) { std::ignore = inner_.pingPong("x", makeImage()); });
			}
		);
		builder.repeat(1, [](ref<GroupBuilder> group_, u32) { std::ignore = group_.pingPong("x", makeImage()); });
		builder.repeat(1, [](ref<GroupBuilder> group_, u32) { std::ignore = group_.pingPong("x", makeImage()); });

		ASSERT_EQ(decl.resources.size(), 8uLL);
		auto names = DenseSet<std::string> {};
		for (const auto& resource : decl.resources) {
			names.insert(std::string { resource.name });
		}

		EXPECT_EQ(names.size(), 8uLL);
	}

	TEST(Declare, SameNameReturnsSameHandle) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto first = builder.resource("t", makeImage(), Lifetime::eTransient);
		builder.pass<NoBody>("a").writes(first, Access::eColorWrite);
		const auto second = builder.resource("t", makeImage(), Lifetime::eTransient);
		builder.pass<NoBody>("b").writes(second, Access::eColorWrite);

		EXPECT_EQ(first, second);
		EXPECT_EQ(decl.resources.size(), 1uLL);
		EXPECT_EQ(decl.passes[1].writes[0].version, (Version { first, 2 }));
		EXPECT_TRUE(decl.diagnostics.empty());
	}

	TEST(Declare, RepeatKeepsIterationsDistinct) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };

		builder.repeat(
			2,
			[](ref<GroupBuilder> group_, u32) {
				const auto color = group_.resource("t", makeImage(), Lifetime::eTransient);
				group_.pass<NoBody>("p").writes(color, Access::eColorWrite);
			}
		);

		ASSERT_EQ(decl.resources.size(), 2uLL);
		EXPECT_EQ(decl.resources[0].name, "t#0");
		EXPECT_EQ(decl.resources[1].name, "t#1");
	}

	namespace {
		SizeRule fixedBytes(const u64 bytes_) {
			return SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = bytes_, .stride = 0, .countName = "", .capacity = 0, .growth = 1.F };
		}
	}

	TEST(Declare, ReadbackAddsTargetAndCopyPass) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto counters = builder.resource("counters", BufferDesc { .size = fixedBytes(64) }, Lifetime::eTransient);
		builder.pass<NoBody>("fill").writes(counters, Access::eStorageWrite);
		const auto handle = builder.readback(counters);

		ASSERT_EQ(decl.readbacks.size(), 1uLL);
		EXPECT_EQ(handle, ReadbackHandle { 0u });
		const auto& readback = decl.readbacks[0];
		EXPECT_EQ(readback.name, "counters");
		EXPECT_EQ(readback.source.handle, counters);

		const auto& target = decl.resources[readback.target.index];
		EXPECT_EQ(target.name, "counters::readback");
		EXPECT_EQ(target.lifetime, Lifetime::eReadback);
		ASSERT_TRUE(target.resting.has_value());
		EXPECT_EQ(target.resting->layout, vk::ImageLayout::eUndefined);
		EXPECT_EQ(target.resting->access.unwrap, AccessFlags { Access::eHostRead }.unwrap);
		ASSERT_TRUE(target.desc.is<BufferDesc>());
		EXPECT_EQ(target.desc.as<BufferDesc>().size, fixedBytes(64));

		const auto& pass = decl.passes[readback.pass.index];
		EXPECT_EQ(pass.name, "counters::readback");
		EXPECT_EQ(pass.kind, PassKind::eTransfer);
		EXPECT_EQ(pass.runs, RunPolicy::eWhenReadbackSlotFree);
		ASSERT_EQ(pass.reads.size(), 1uLL);
		EXPECT_EQ(pass.reads[0].view.handle, counters);
		EXPECT_EQ(pass.reads[0].access.unwrap, AccessFlags { Access::eTransferSrc }.unwrap);
		ASSERT_EQ(pass.writes.size(), 1uLL);
		EXPECT_EQ(pass.writes[0].view.handle, readback.target);
		EXPECT_EQ(pass.writes[0].access.unwrap, AccessFlags { Access::eTransferDst }.unwrap);
		EXPECT_TRUE(decl.diagnostics.empty());
		EXPECT_FALSE(validates(decl, "run-policy-needs-persistent-output"));
	}

	TEST(Declare, SecondReadbackOfOneSourceReturnsTheFirst) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto counters = builder.resource("counters", BufferDesc { .size = fixedBytes(64) }, Lifetime::eTransient);
		builder.pass<NoBody>("fill").writes(counters, Access::eStorageWrite);

		const auto first = builder.readback(counters);
		const auto second = builder.readback(counters);

		EXPECT_EQ(first, second);
		EXPECT_EQ(decl.readbacks.size(), 1uLL);
		EXPECT_EQ(decl.resources.size(), 2uLL);
		EXPECT_EQ(decl.passes.size(), 2uLL);
		EXPECT_TRUE(decl.diagnostics.empty());
	}

	TEST(Declare, ReadbackOfAnAccelIsRG0023) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto accel = builder.resource("tlas", AccelDesc { .topLevel = true, .maxInstances = fixedBytes(4) }, Lifetime::eTransient);
		const auto passes = decl.passes.size();
		const auto resources = decl.resources.size();

		std::ignore = builder.readback(accel);

		ASSERT_EQ(decl.diagnostics.size(), 1uLL);
		EXPECT_EQ(decl.diagnostics[0].code()->key, "readback-unsupported-resource");
		EXPECT_TRUE(decl.readbacks.empty());
		EXPECT_EQ(decl.passes.size(), passes);
		EXPECT_EQ(decl.resources.size(), resources);
	}

	TEST(Declare, ReadbackPolicyOnANonReadbackWriteIsRG0014) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto transient = builder.resource("t", BufferDesc { .size = fixedBytes(16) }, Lifetime::eTransient);
		// PassBuilder also reports RG0009 for the transient; validate() is what must report RG0014.
		builder.pass<NoBody>("user").writes(transient, Access::eStorageWrite).pass().runs(RunPolicy::eWhenReadbackSlotFree);
		EXPECT_TRUE(validates(decl, "run-policy-needs-persistent-output"));
	}

	TEST(Declare, ReadbackLifetimeWithoutReadbackIsRG0024) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto stray = builder.resource(
			"stray",
			BufferDesc { .size = fixedBytes(16) },
			Lifetime::eReadback,
			Unwritten::eError,
			RestingState { vk::ImageLayout::eUndefined, Access::eHostRead }
		);
		builder.pass<NoBody>("copy").kind(PassKind::eTransfer).writes(stray, Access::eTransferDst);
		EXPECT_TRUE(validates(decl, "readback-lifetime-without-readback"));
	}

	TEST(Declare, ReadbackOfOneSourceInTwoBranchesIsDiagnosed) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto counters = builder.resource("counters", BufferDesc { .size = fixedBytes(64) }, Lifetime::eTransient);
		builder.pass<NoBody>("fill").writes(counters, Access::eStorageWrite);

		auto sw = builder.switch_("mode", 2);
		sw.branch(0, [&](ref<GroupBuilder> g_) { std::ignore = g_.readback(counters); });
		sw.branch(1, [&](ref<GroupBuilder> g_) { std::ignore = g_.readback(counters); });

		ASSERT_EQ(decl.diagnostics.size(), 1uLL);
		EXPECT_EQ(decl.diagnostics[0].code()->key, "conflicting-readback");
		EXPECT_EQ(decl.readbacks.size(), 1uLL);
	}

	TEST(Declare, ReadbackOfOneSourceWithAnotherViewIsDiagnosed) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto image = builder.resource("img", makeImage(), Lifetime::eTransient);
		builder.pass<NoBody>("draw").writes(image, Access::eColorWrite);

		std::ignore = builder.readback(image);
		auto other = whole(image);
		other.mips = Range { 1u, 1u };
		std::ignore = builder.readback(other);

		ASSERT_EQ(decl.diagnostics.size(), 1uLL);
		EXPECT_EQ(decl.diagnostics[0].code()->key, "conflicting-readback");
	}

	TEST(Declare, ReadbackOfAnImageDeclaresAFixedZeroTarget) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto image = builder.resource("img", makeImage(), Lifetime::eTransient);
		builder.pass<NoBody>("draw").writes(image, Access::eColorWrite);

		std::ignore = builder.readback(image);

		ASSERT_EQ(decl.readbacks.size(), 1uLL);
		EXPECT_EQ(decl.readbacks[0].name, "img");
		const auto& target = decl.resources[decl.readbacks[0].target.index];
		EXPECT_EQ(target.name, "img::readback");
		EXPECT_EQ(target.desc.as<BufferDesc>().size, fixedBytes(0));
		EXPECT_EQ(decl.passes[decl.readbacks[0].pass.index].name, "img::readback");
		EXPECT_TRUE(decl.diagnostics.empty());
	}

	TEST(Declare, ReadbackPolicyOnAUserPassWritingAReadbackTargetIsRG0014) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto stray = builder.resource(
			"stray",
			BufferDesc { .size = fixedBytes(16) },
			Lifetime::eReadback,
			Unwritten::eError,
			RestingState { vk::ImageLayout::eUndefined, Access::eHostRead }
		);
		builder.pass<NoBody>("user").writes(stray, Access::eTransferDst).pass().runs(RunPolicy::eWhenReadbackSlotFree);
		EXPECT_TRUE(validates(decl, "run-policy-needs-persistent-output"));
	}
}
