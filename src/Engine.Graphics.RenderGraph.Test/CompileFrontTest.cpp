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

		EffectRef makeEffect(StringView name_) {
			return make_smr<const engine::accel::AccelerationEffect>(
				new engine::accel::AccelerationEffect { Guid {}, String { name_ }, Vector<smr<engine::accel::Stage>> {} }
			);
		}

		ir::InterfaceEntry entry(String id_, ir::BindClass cls_, ir::StorageAccess access_ = ir::StorageAccess::eNone, u32 line_ = 0u) {
			return ir::InterfaceEntry {
				.id = std::move(id_),
				.mode = ir::BindMode::eBind,
				.cls = cls_,
				.at = line_ ?
				engine::diag::Location {
					engine::diag::SourceSpan { .file = "fake.asl", .begin = 0u, .end = 0u, .line = line_, .column = 1u }
				} :
				engine::diag::Location {},
				.access = access_
			};
		}

		/** Maps an effect name to its interface, so tests need no shader compiler. */
		class FakeInterfaces final :
			public InterfaceSource {
		public:
			DenseMap<String, ir::InterfaceDesc> interfaces;
			DenseMap<String, Vector<String>> materials;

			Result<Vector<ir::InterfaceDesc>, engine::diag::Diagnostic>
			interfacesOf(EffectRef effect_, ref<const Specialisation>) override {
				return Expected<Vector<ir::InterfaceDesc>> { Vector<ir::InterfaceDesc> { interfaces.at(effect_->getName()) } };
			}

			Vector<String> materialBindingIds(EffectRef effect_) override {
				const auto found = materials.find(effect_->getName());
				return found != materials.end() ? found->second : Vector<String> {};
			}
		};

		/** Fails every lookup, the way a shader compile error would. */
		class FailingInterfaces final :
			public InterfaceSource {
		public:
			Result<Vector<ir::InterfaceDesc>, engine::diag::Diagnostic> interfacesOf(EffectRef, ref<const Specialisation>) override {
				return engine::diag::Diagnostic::error(codes::rg("missing-provider"), "no interface");
			}

			Vector<String> materialBindingIds(EffectRef) override {
				return {};
			}
		};

		class EffectPassBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "effectPass";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto color = builder_.resource("sceneColor", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("shade").effect(makeEffect("shade")).writes(color, Access::eColorWrite);
				builder_.slot(slot("lighting")).contributes(color);
			}
		};

		bool hasEdge(ref<const ExpandedGraph> graph_, u32 from_, u32 to_) {
			return std::ranges::any_of(edges(graph_), [&](const auto& e_) { return e_.from.index == from_ && e_.to.index == to_; });
		}

		bool hasCode(ref<const Vector<engine::diag::Diagnostic>> diags_, StringView key_) {
			return std::ranges::any_of(diags_, [&](const auto& d_) { return d_.code() != nullptr && d_.code()->key == key_; });
		}

		ExpandedGraph graphOf(ref<const Declaration> decl_) {
			auto graph = ExpandedGraph {};
			graph.declaration = decl_;
			graph.live.assign(decl_.passes.size(), true);
			return graph;
		}

		class FnBlock final :
			public EffectBlock {
		public:
			FnBlock(StringView name_, std::function<void(ref<BlockBuilder>)> declare_) :
				_name(name_),
				_declare(std::move(declare_)) {}

		private:
			StringView _name;
			std::function<void(ref<BlockBuilder>)> _declare;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return _name;
			}

			void declare(ref<BlockBuilder> builder_) const override {
				_declare(builder_);
			}
		};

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

		class IblBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "ibl";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("iblDiffuse"));
				builder_.requires_(feature("sceneView"));
				const auto irradiance = builder_.resource("irradiance", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("iblConvolve").writes(irradiance, Access::eColorWrite);
				builder_.slot(slot("lighting")).contributes(irradiance);
			}
		};
	}

	TEST(CompileFront, MissingProviderIsRG0001) {
		auto registry = BlockRegistry {};
		ASSERT_TRUE(registry.add(make_uptr<SceneBlock>()).has_value());
		const auto shape = Shape { "forward", { slot("lighting") } };

		const auto result = expand(shape, registry, FeatureSet { feature("sceneView"), feature("volumetricFog") });

		ASSERT_FALSE(result.has_value());
		ASSERT_TRUE(hasCode(result.error(), "missing-provider"));
		EXPECT_EQ(engine::diag::formatCode(result.error()[0].code()->code), "RG0001");
	}

	TEST(CompileFront, InterfaceEntriesBecomeEdges) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		[[maybe_unused]] const auto gbuffer = builder.resource("gbuffer", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("geometry").effect(makeEffect("geometry"));
		builder.pass<NoBody>("lighting").effect(makeEffect("lighting"));

		auto source = FakeInterfaces {};
		source.interfaces["geometry"].entries.push_back(entry("gbuffer", ir::BindClass::eStorageImage, ir::StorageAccess::eWriteOnly));
		source.interfaces["lighting"].entries.push_back(entry("gbuffer", ir::BindClass::eTexture));

		auto graph = graphOf(decl);
		EXPECT_TRUE(bind(graph, source).empty());
		EXPECT_TRUE(hasEdge(graph, 0u, 1u));
	}

	TEST(CompileFront, InterfaceLookupErrorIsReportedByBind) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		builder.pass<NoBody>("geometry").effect(makeEffect("geometry"));

		auto source = FailingInterfaces {};
		auto graph = graphOf(decl);
		const auto diags = bind(graph, source);

		ASSERT_EQ(diags.size(), 1uLL);
		EXPECT_TRUE(hasCode(diags, "missing-provider"));
	}

	TEST(CompileFront, ResolvedSurvivesCompile) {
		class ConsumerBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override { return "consumer"; }

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto color = builder_.resource("sceneColor", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("produce").writes(color, Access::eStorageWrite);
				builder_.pass<NoBody>("consume").effect(makeEffect("consume"));
				builder_.slot(slot("lighting")).contributes(color);
			}
		};

		auto registry = BlockRegistry {};
		ASSERT_TRUE(registry.add(make_uptr<ConsumerBlock>()).has_value());
		const auto shape = Shape { "forward", { slot("lighting") } };
		auto source = FakeInterfaces {};
		source.interfaces["consume"].entries.push_back(entry("sceneColor", ir::BindClass::eTexture));
		auto compiler = GraphCompiler {};

		const auto result = compiler.compile(shape, registry, FeatureSet { feature("sceneView") }, Settings {}, source);

		ASSERT_TRUE(result.has_value());
		const auto& passes = (*result)->graph().declaration.passes;
		const auto consume = std::ranges::find(passes, "consume", &DeclaredPass::name);
		ASSERT_NE(consume, passes.end());
		ASSERT_EQ(consume->resolved.size(), 1uLL);
		EXPECT_EQ(consume->resolved[0].id, "sceneColor");
	}

	TEST(CompileFront, CompileStopsAfterBindError) {
		auto registry = BlockRegistry {};
		ASSERT_TRUE(registry.add(make_uptr<EffectPassBlock>()).has_value());
		const auto shape = Shape { "forward", { slot("lighting") } };
		auto source = FailingInterfaces {};
		auto compiler = GraphCompiler {};

		const auto result = compiler.compile(shape, registry, FeatureSet { feature("sceneView") }, Settings {}, source);

		ASSERT_FALSE(result.has_value());
		ASSERT_EQ(result.error().size(), 1uLL);
		EXPECT_TRUE(hasCode(result.error(), "missing-provider"));
	}

	TEST(CompileFront, BindRenameMatchesOtherResource) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto bloom = builder.resource("bloomChain", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("downsample").writes(bloom, Access::eStorageWrite);
		builder.pass<NoBody>("composite").effect(makeEffect("composite")).bind("source", bloom);

		auto source = FakeInterfaces {};
		source.interfaces["composite"].entries.push_back(entry("source", ir::BindClass::eTexture));

		auto graph = graphOf(decl);
		EXPECT_TRUE(bind(graph, source).empty());
		EXPECT_TRUE(hasEdge(graph, 0u, 1u));
	}

	TEST(CompileFront, BoundMipOutsideTheDeclaredOneGetsItsOwnRead) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		auto desc = makeImage();
		desc.mips = 2;
		const auto chain = builder.resource("chain", desc, Lifetime::eTransient, Unwritten::eClear);
		const auto mipOf = [&](const u32 mip_) {
			auto view = whole(chain);
			view.mips = Range { mip_, 1u };
			return view;
		};
		builder.pass<NoBody>("fill").writes(chain, Access::eStorageWrite);
		builder.pass<NoBody>("read").effect(makeEffect("read")).reads(mipOf(0u), Access::eSampled).bind("source", mipOf(1u));

		auto source = FakeInterfaces {};
		source.interfaces["read"].entries.push_back(entry("source", ir::BindClass::eTexture));

		auto graph = graphOf(decl);
		EXPECT_TRUE(bind(graph, source).empty());
		const auto& reads = graph.declaration.passes[1].reads;
		ASSERT_EQ(reads.size(), 2uz);
		EXPECT_EQ(reads[1].view.mips.first, 1u);
		EXPECT_TRUE(reads[1].access & Access::eSampled);
	}

	TEST(CompileFront, MaterialBindingIdsAreNotGraphResources) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		[[maybe_unused]] const auto albedo = builder.resource("albedo", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("geometry").effect(makeEffect("geometry"));

		auto source = FakeInterfaces {};
		source.interfaces["geometry"].entries.push_back(entry("albedo", ir::BindClass::eTexture));
		source.interfaces["geometry"].entries.push_back(entry("pc", ir::BindClass::ePushConstant));
		source.materials["geometry"] = { "albedo" };

		auto graph = graphOf(decl);
		EXPECT_TRUE(bind(graph, source).empty());
		EXPECT_TRUE(graph.declaration.passes[0].reads.empty());
		EXPECT_TRUE(graph.declaration.passes[0].writes.empty());
	}

	TEST(CompileFront, ProvidedIdPassesTheContract) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		builder.pass<NoBody>("geometry").effect(makeEffect("geometry")).provides("smp");

		auto source = FakeInterfaces {};
		source.interfaces["geometry"].entries.push_back(entry("smp", ir::BindClass::eSampler));

		auto graph = graphOf(decl);
		EXPECT_TRUE(bind(graph, source).empty());
	}

	TEST(CompileFront, UnknownProvidedIdIsReported) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		builder.pass<NoBody>("geometry").effect(makeEffect("geometry")).provides("typo");

		auto source = FakeInterfaces {};
		source.interfaces["geometry"].entries.push_back(entry("smp", ir::BindClass::eSampler));
		source.materials["geometry"] = { "smp" };

		auto graph = graphOf(decl);
		const auto diags = bind(graph, source);
		ASSERT_EQ(diags.size(), 1uLL);
		EXPECT_EQ(diags[0].code()->key, "unknown-provided-bind");
	}

	TEST(CompileFront, ResolvedKeepsRenamedAndNamedEntries) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto bloom = builder.resource("bloomChain", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		const auto depth = builder.resource("depth", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("downsample").writes(bloom, Access::eStorageWrite);
		builder.pass<NoBody>("downsample2").writes(depth, Access::eStorageWrite);
		builder.pass<NoBody>("composite").effect(makeEffect("composite")).bind("source", bloom).reads(depth, Access::eSampled);

		auto source = FakeInterfaces {};
		source.interfaces["composite"].entries.push_back(entry("source", ir::BindClass::eTexture));
		source.interfaces["composite"].entries.push_back(entry("depth", ir::BindClass::eTexture));

		auto graph = graphOf(decl);
		EXPECT_TRUE(bind(graph, source).empty());
		const auto& resolved = graph.declaration.passes[2].resolved;
		ASSERT_EQ(resolved.size(), 2uLL);
		EXPECT_EQ(resolved[0].view.handle, bloom);
		EXPECT_EQ(resolved[1].view.handle, depth);
	}

	TEST(CompileFront, ReadonlyStorageIsARead) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		[[maybe_unused]] const auto instances = builder.import(
			"instances",
			BufferDesc {
				.size = SizeRule {
					.mode = SizeRule::Mode::eFixed, .bytes = 256uLL, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
				}
			},
			RestingState { vk::ImageLayout::eUndefined, Access::eStorageRead }
		);
		builder.pass<NoBody>("cull").effect(makeEffect("cull"));
		builder.pass<NoBody>("draw").effect(makeEffect("draw"));

		auto source = FakeInterfaces {};
		source.interfaces["cull"].entries.push_back(entry("instances", ir::BindClass::eStorageBuffer, ir::StorageAccess::eReadOnly));
		source.interfaces["draw"].entries.push_back(entry("instances", ir::BindClass::eStorageBuffer, ir::StorageAccess::eReadOnly));

		auto graph = graphOf(decl);
		EXPECT_TRUE(bind(graph, source).empty());
		EXPECT_EQ(graph.declaration.passes[0].reads.size(), 1uLL);
		EXPECT_EQ(graph.declaration.passes[1].reads.size(), 1uLL);
		EXPECT_FALSE(hasEdge(graph, 0u, 1u));
		EXPECT_FALSE(hasEdge(graph, 1u, 0u));
	}

	TEST(CompileFront, ContractMismatchCarriesBothLocations) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto depth = builder.resource("depth", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		// the pass below is declared on the next line
		const auto line = std::source_location::current().line() + 1u;
		builder.pass<NoBody>("ssao").effect(makeEffect("ssao")).reads(depth, Access::eSampled);

		auto source = FakeInterfaces {};
		source.interfaces["ssao"].entries.push_back(entry("depth", ir::BindClass::eStorageImage, ir::StorageAccess::eReadOnly, 42u));

		auto graph = graphOf(decl);
		const auto diags = bind(graph, source);
		ASSERT_EQ(diags.size(), 1uLL);
		ASSERT_EQ(diags[0].code()->key, "contract-class-mismatch");
		ASSERT_TRUE(diags[0].primary().is<engine::diag::SourceSpan>());
		EXPECT_EQ(diags[0].primary().as<engine::diag::SourceSpan>().line, 42u);
		EXPECT_TRUE(
			std::ranges::any_of(
				diags[0].labels(),
				[&](const auto& l_) { return l_.at.template is<engine::diag::SourceSpan>() && l_.at.template as<engine::diag::SourceSpan>().
					line == line; }
			)
		);
	}

	TEST(CompileFront, ReadWithoutWriterIsRG0002) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto ao = builder.resource("ao", makeImage(), Lifetime::eTransient);
		builder.pass<NoBody>("blur").reads(ao, Access::eSampled);

		const auto diags = validate(graphOf(decl));
		ASSERT_TRUE(hasCode(diags, "read-without-writer"));
		EXPECT_NE(diags[0].message().find("blur"), String::npos);
	}

	TEST(CompileFront, UnwrittenClearCountsAsWriter) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto ao = builder.resource("ao", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("blur").reads(ao, Access::eSampled);

		EXPECT_TRUE(validate(graphOf(decl)).empty());
	}

	TEST(CompileFront, UnreachedPassIsPruned) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		const auto scratch = builder.resource("scratch", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("shade").writes(color, Access::eColorWrite);
		builder.pass<NoBody>("debug").writes(scratch, Access::eColorWrite);
		builder.slot(slot("lighting")).contributes(color);

		auto graph = graphOf(decl);
		prune(graph);
		EXPECT_TRUE(graph.live[0]);
		EXPECT_FALSE(graph.live[1]);
	}

	TEST(CompileFront, ReadOnlyPassKeepsItsProducer) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto scratch = builder.resource("scratch", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("produce").writes(scratch, Access::eColorWrite);
		builder.pass<NoBody>("readback").reads(scratch, Access::eTransferSrc);

		auto graph = graphOf(decl);
		prune(graph);
		EXPECT_TRUE(graph.live[0]);
		EXPECT_TRUE(graph.live[1]);
	}

	TEST(CompileFront, IblPrunedWhenFeatureAbsent) {
		auto registry = BlockRegistry {};
		ASSERT_TRUE(registry.add(make_uptr<SceneBlock>()).has_value());
		ASSERT_TRUE(registry.add(make_uptr<IblBlock>()).has_value());
		const auto shape = Shape { "forward", { slot("lighting") } };

		auto without = expand(shape, registry, FeatureSet { feature("sceneView") });
		ASSERT_TRUE(without.has_value());
		prune(*without);
		EXPECT_FALSE(std::ranges::contains(without->declaration.passes, String { "iblConvolve" }, &DeclaredPass::name));
		EXPECT_TRUE(std::ranges::all_of(without->live, std::identity {}));

		auto with = expand(shape, registry, FeatureSet { feature("iblDiffuse") });
		ASSERT_TRUE(with.has_value());
		prune(*with);
		EXPECT_EQ(with->declaration.passes.size(), 2uLL);
		EXPECT_TRUE(std::ranges::all_of(with->live, std::identity {}));
	}

	TEST(CompileFront, InterfaceWriteOrdersBeforeLaterExplicitReader) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto target = builder.resource("target", makeImage(), Lifetime::eTransient, Unwritten::eError);
		builder.pass<NoBody>("produce").effect(makeEffect("produce"));
		builder.pass<NoBody>("consume").reads(target, Access::eSampled);
		builder.pass<NoBody>("overwrite").writes(target, Access::eColorWrite);

		auto source = FakeInterfaces {};
		source.interfaces["produce"].entries.push_back(entry("target", ir::BindClass::eStorageImage, ir::StorageAccess::eWriteOnly));

		auto graph = graphOf(decl);
		ASSERT_TRUE(bind(graph, source).empty());
		EXPECT_TRUE(validate(graph).empty());
		EXPECT_TRUE(hasEdge(graph, 0u, 1u));
		EXPECT_FALSE(hasEdge(graph, 1u, 0u));
		EXPECT_TRUE(hasEdge(graph, 0u, 2u));
		EXPECT_FALSE(hasEdge(graph, 2u, 0u));
	}

	TEST(CompileFront, SwitchBranchWritersAreUnordered) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(color, Access::eColorWrite); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("high").writes(color, Access::eColorWrite); });

		const auto graph = graphOf(decl);
		EXPECT_FALSE(hasEdge(graph, 0u, 1u));
		EXPECT_FALSE(hasEdge(graph, 1u, 0u));
		EXPECT_FALSE(hasCode(validate(graph), "unordered-writers"));
	}

	TEST(CompileFront, ReadAfterSwitchOfBranchOnlyWriteIsRG0002) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", makeImage(), Lifetime::eTransient, Unwritten::eError);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(color, Access::eColorWrite); })
			.branch(1u, [](ref<GroupBuilder>) {});
		builder.pass<NoBody>("resolve").reads(color, Access::eSampled);

		const auto diags = validate(graphOf(decl));
		ASSERT_TRUE(hasCode(diags, "read-without-writer"));
		EXPECT_EQ(engine::diag::formatCode(diags[0].code()->code), "RG0002");
		EXPECT_NE(diags[0].message().find("resolve"), String::npos);
	}

	TEST(CompileFront, ReadAfterSwitchWithUnwrittenClearIsValid) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(color, Access::eColorWrite); })
			.branch(1u, [](ref<GroupBuilder>) {});
		builder.pass<NoBody>("resolve").reads(color, Access::eSampled);

		EXPECT_TRUE(validate(graphOf(decl)).empty());
	}

	TEST(CompileFront, DivergeBranchWritersAreRG0003) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.diverge("split", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("left").writes(color, Access::eColorWrite); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("right").writes(color, Access::eColorWrite); });

		const auto diags = validate(graphOf(decl));
		ASSERT_TRUE(hasCode(diags, "unordered-writers"));
		EXPECT_EQ(engine::diag::formatCode(diags[0].code()->code), "RG0003");
	}

	TEST(CompileFront, MismatchedRedeclarationIsRG0004) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		[[maybe_unused]] const auto image = builder.resource("shared", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		[[maybe_unused]] const auto buffer = builder.resource(
			"shared",
			BufferDesc {
				.size = SizeRule {
					.mode = SizeRule::Mode::eFixed, .bytes = 256uLL, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
				}
			},
			Lifetime::eTransient,
			Unwritten::eClear
		);

		const auto diags = validate(graphOf(decl));
		ASSERT_TRUE(hasCode(diags, "incompatible-description"));
		EXPECT_EQ(engine::diag::formatCode(diags[0].code()->code), "RG0004");
	}

	TEST(CompileFront, PartialMipFirstWriteIsRG0006) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", makeImage(), Lifetime::eTransient, Unwritten::eError);
		auto view = whole(color);
		view.mips = Range { 0u, 1u };
		builder.pass<NoBody>("top").writes(view, Access::eColorWrite);

		const auto diags = validate(graphOf(decl));
		ASSERT_TRUE(hasCode(diags, "partial-first-write"));
		EXPECT_EQ(engine::diag::formatCode(diags[0].code()->code), "RG0006");
	}

	TEST(CompileFront, AspectSubsetFirstWriteIsRG0006) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto depth = builder.resource("depth", makeImage(), Lifetime::eTransient, Unwritten::eError);
		auto view = whole(depth);
		view.aspect = vk::ImageAspectFlagBits::eStencil;
		builder.pass<NoBody>("stencil").writes(view, Access::eDepthWrite);

		EXPECT_TRUE(hasCode(validate(graphOf(decl)), "partial-first-write"));
	}

	TEST(CompileFront, LoadingColorFirstWriteIsRG0006) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", makeImage(), Lifetime::eTransient, Unwritten::eError);
		builder.pass<NoBody>("blend").writes(color, Access::eColorWrite).pass().reads(color, Access::eSampled);

		EXPECT_TRUE(hasCode(validate(graphOf(decl)), "partial-first-write"));
	}

	TEST(CompileFront, ReadWriteStorageFirstWriteIsRG0006) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		[[maybe_unused]] const auto accum = builder.resource("accum", makeImage(), Lifetime::eTransient, Unwritten::eError);
		builder.pass<NoBody>("accumulate").effect(makeEffect("accumulate"));

		auto source = FakeInterfaces {};
		source.interfaces["accumulate"].entries.push_back(entry("accum", ir::BindClass::eStorageImage, ir::StorageAccess::eReadWrite));

		auto graph = graphOf(decl);
		ASSERT_TRUE(bind(graph, source).empty());
		EXPECT_TRUE(hasCode(validate(graph), "partial-first-write"));
	}

	TEST(CompileFront, WriterBeforeSwitchOrdersBeforeEveryBranch) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("base").writes(color, Access::eColorWrite);
		builder.pass<NoBody>("probe").reads(color, Access::eSampled);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(color, Access::eColorWrite); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("high").writes(color, Access::eColorWrite); });

		const auto graph = graphOf(decl);
		for (const u32 branchWriter : { 2u, 3u }) {
			EXPECT_TRUE(hasEdge(graph, 0u, branchWriter)) << branchWriter;
			EXPECT_TRUE(hasEdge(graph, 1u, branchWriter)) << branchWriter;
		}
		EXPECT_FALSE(hasEdge(graph, 2u, 3u));
	}

	TEST(CompileFront, PinnedReadIsNotShiftedByInterfaceWrite) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto target = builder.resource("target", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		const auto first = Version { builder.pass<NoBody>("first").writes(target, Access::eColorWrite) };
		builder.pass<NoBody>("produce").effect(makeEffect("produce"));
		builder.pass<NoBody>("inspect").reads(first, Access::eSampled);

		auto source = FakeInterfaces {};
		source.interfaces["produce"].entries.push_back(entry("target", ir::BindClass::eStorageImage, ir::StorageAccess::eWriteOnly));

		auto graph = graphOf(decl);
		ASSERT_TRUE(bind(graph, source).empty());
		EXPECT_EQ(graph.declaration.passes[2].reads[0].version.n, first.n);
		EXPECT_FALSE(hasEdge(graph, 1u, 2u));
	}

	TEST(CompileFront, PinnedReadFollowsRenumberedWrite) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto target = builder.resource("target", makeImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("produce").effect(makeEffect("produce"));
		const auto first = Version { builder.pass<NoBody>("first").writes(target, Access::eColorWrite) };
		builder.pass<NoBody>("inspect").reads(first, Access::eSampled);

		auto source = FakeInterfaces {};
		source.interfaces["produce"].entries.push_back(entry("target", ir::BindClass::eStorageImage, ir::StorageAccess::eWriteOnly));

		auto graph = graphOf(decl);
		ASSERT_TRUE(bind(graph, source).empty());
		EXPECT_EQ(graph.declaration.passes[2].reads[0].version.n, graph.declaration.passes[1].writes[0].version.n);
		EXPECT_TRUE(hasEdge(graph, 1u, 2u));
	}

	TEST(CompileFront, ValidateRejectsNonPositiveScaleAndBadGrowth) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		auto image = makeImage();
		image.extent.scale = -1.F;
		std::ignore = builder.resource("badScale", image, Lifetime::eTransient, Unwritten::eClear);
		std::ignore = builder.resource(
			"badGrowth",
			BufferDesc {
				SizeRule { .mode = SizeRule::Mode::eSceneCount, .bytes = 0, .stride = 4, .countName = {}, .capacity = 8, .growth = 1.F }
			},
			Lifetime::eTransient,
			Unwritten::eClear
		);
		std::ignore = builder.resource("ok", makeImage(), Lifetime::eTransient, Unwritten::eClear);

		const auto nan = std::numeric_limits<f32>::quiet_NaN();
		const auto inf = std::numeric_limits<f32>::infinity();
		const auto growthOf = [](f32 growth_) {
			return BufferDesc {
				SizeRule { .mode = SizeRule::Mode::eSceneCount, .bytes = 0, .stride = 4, .countName = {}, .capacity = 8, .growth = growth_ }
			};
		};
		for (const auto scale : { nan, inf, 0.F }) {
			image.extent.scale = scale;
			std::ignore = builder.resource(std::format("scale{}", scale), image, Lifetime::eTransient, Unwritten::eClear);
		}
		for (const auto growth : { 0.5F, nan, inf }) {
			std::ignore = builder.resource(std::format("growth{}", growth), growthOf(growth), Lifetime::eTransient, Unwritten::eClear);
		}

		std::ignore = builder.resource(
			"badTile", BufferDesc { SizeRule { .mode = SizeRule::Mode::ePerTargetTile, .stride = 4 } }, Lifetime::eTransient, Unwritten::eClear
		);
		std::ignore = builder.resource(
			"badAccelTile",
			AccelDesc { .maxInstances = SizeRule { .mode = SizeRule::Mode::ePerTargetTile, .stride = 4 } },
			Lifetime::eTransient,
			Unwritten::eClear
		);

		const auto diags = validate(graphOf(decl));
		ASSERT_EQ(diags.size(), 10uLL);
		for (const auto& diag : diags) {
			ASSERT_NE(diag.code(), nullptr);
			EXPECT_EQ(diag.code()->key, "invalid-resource-size");
		}
	}

	TEST(CompileFront, CompiledGraphKeepsWarnings) {
		auto warnings = Vector<engine::diag::Diagnostic> {};
		warnings.push_back(engine::diag::Diagnostic::warning(codes::rg("invalid-resource-size"), "soft"));
		const auto compiled = CompiledGraph {
			GraphKey {}, ExpandedGraph {}, {}, Lifetimes {}, FrameBarriers {}, {}, {}, std::move(warnings)
		};

		ASSERT_EQ(compiled.warnings().size(), 1uz);
		EXPECT_EQ(compiled.warnings()[0].severity(), engine::diag::Severity::eWarning);
		EXPECT_EQ(compiled.warnings()[0].code()->key, "invalid-resource-size");
	}

	TEST(CompileFront, CompiledGraphHasOneSitePerPassNamedAfterIt) {
		auto registry = BlockRegistry {};
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("sky", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("sky"));
				const auto color = builder_.resource("sceneColor", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("sky").before(slot("lighting")).writes(color, Access::eColorWrite);
			})).has_value()
		);
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("depth", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("depth"));
				const auto color = builder_.resource("sceneColor", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("depth").in(slot("depth")).writes(color, Access::eColorWrite);
			})).has_value()
		);
		const auto shape = Shape { "forward", { slot("depth"), slot("lighting") } };
		auto graph = expand(shape, registry, FeatureSet { feature("sky"), feature("depth") });
		ASSERT_TRUE(graph.has_value());
		ASSERT_EQ(graph->declaration.passes.size(), 2uLL);

		const auto compiled = CompiledGraph {
			GraphKey {}, std::move(graph).value(), { PassHandle { 1u }, PassHandle { 0u } }, Lifetimes {}, FrameBarriers {}, {}, {}
		};

		ASSERT_EQ(compiled.passSites().size(), 2uz);
		EXPECT_EQ(std::string_view { compiled.passSites()[0]->name }, "sky");
		EXPECT_EQ(std::string_view { compiled.passSites()[1]->name }, "depth");
	}

	TEST(CompileFront, TwoBlockWriteChain) {
		auto registry = BlockRegistry {};
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("sky", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("sky"));
				const auto color = builder_.resource("sceneColor", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("sky").before(slot("lighting")).writes(color, Access::eColorWrite);
			})).has_value()
		);
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("depth", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("depth"));
				const auto color = builder_.resource("sceneColor", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("depth").in(slot("depth")).writes(color, Access::eColorWrite);
			})).has_value()
		);
		const auto shape = Shape { "forward", { slot("depth"), slot("lighting") } };

		const auto graph = expand(shape, registry, FeatureSet { feature("sky"), feature("depth") });

		ASSERT_TRUE(graph.has_value());
		ASSERT_EQ(graph->declaration.resources.size(), 1uLL);
		ASSERT_EQ(graph->declaration.passes.size(), 2uLL);
		EXPECT_EQ(graph->declaration.passes[0].name, "depth");
		EXPECT_EQ(graph->declaration.passes[1].writes[0].version, (Version { ResourceHandle { 0u }, 2 }));
		EXPECT_TRUE(hasEdge(*graph, 0u, 1u));
		EXPECT_TRUE(validate(*graph).empty());
	}

	TEST(CompileFront, BlockOrderIndependentOfFeatureOrder) {
		auto registry = BlockRegistry {};
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("late", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("a"));
				const auto color = builder_.resource("c", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("late").in(slot("lighting")).writes(color, Access::eColorWrite);
			})).has_value()
		);
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("early", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("b"));
				const auto color = builder_.resource("c", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("early").in(slot("depth")).writes(color, Access::eColorWrite);
			})).has_value()
		);
		const auto shape = Shape { "forward", { slot("depth"), slot("lighting") } };

		const auto ab = expand(shape, registry, FeatureSet { feature("a"), feature("b") });
		const auto ba = expand(shape, registry, FeatureSet { feature("b"), feature("a") });

		ASSERT_TRUE(ab.has_value());
		ASSERT_TRUE(ba.has_value());
		ASSERT_EQ(ab->declaration.passes.size(), 2uLL);
		ASSERT_EQ(ba->declaration.passes.size(), 2uLL);
		for (auto idx = 0uz; idx < 2uz; ++idx) {
			EXPECT_EQ(ab->declaration.passes[idx].name, ba->declaration.passes[idx].name);
			EXPECT_EQ(ab->declaration.passes[idx].writes[0].version, ba->declaration.passes[idx].writes[0].version);
		}
		EXPECT_EQ(ab->declaration.passes[0].name, "early");
	}

	TEST(CompileFront, UnplacedContributorDeclaresBeforePlacedBlock) {
		auto registry = BlockRegistry {};
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("reader", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("reader"));
				const auto lut = builder_.resource("lut", makeImage(), Lifetime::eTransient, Unwritten::eError);
				builder_.pass<NoBody>("use").in(slot("lighting")).reads(lut, Access::eSampled);
			})).has_value()
		);
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("producer", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("producer"));
				const auto lut = builder_.resource("lut", makeImage(), Lifetime::eTransient, Unwritten::eError);
				builder_.pass<NoBody>("make").writes(lut, Access::eColorWrite);
				builder_.slot(slot("lighting")).contributes(lut);
			})).has_value()
		);
		const auto shape = Shape { "forward", { slot("lighting") } };

		const auto graph = expand(shape, registry, FeatureSet { feature("reader"), feature("producer") });

		ASSERT_TRUE(graph.has_value());
		ASSERT_EQ(graph->declaration.passes.size(), 2uLL);
		EXPECT_EQ(graph->declaration.passes[0].name, "make");
		EXPECT_EQ(graph->declaration.passes[1].reads[0].version, (Version { ResourceHandle { 0u }, 1 }));
		EXPECT_TRUE(validate(*graph).empty());
	}

	TEST(CompileFront, IncompatibleMergeIsRG0004) {
		auto registry = BlockRegistry {};
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("one", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("one"));
				[[maybe_unused]] const auto color = builder_.resource("c", makeImage(), Lifetime::eTransient, Unwritten::eClear);
			})).has_value()
		);
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("two", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("two"));
				auto desc = makeImage();
				desc.format = vk::Format::eR8G8B8A8Unorm;
				[[maybe_unused]] const auto color = builder_.resource("c", desc, Lifetime::eTransient, Unwritten::eClear);
			})).has_value()
		);
		const auto shape = Shape { "forward", { slot("lighting") } };

		const auto result = expand(shape, registry, FeatureSet { feature("one"), feature("two") });

		ASSERT_FALSE(result.has_value());
		ASSERT_TRUE(hasCode(result.error(), "incompatible-description"));
		EXPECT_EQ(engine::diag::formatCode(result.error()[0].code()->code), "RG0004");
	}

	TEST(CompileFront, ConflictingRestingIsRG0021) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		[[maybe_unused]] const auto first = builder.import(
			"c",
			makeImage(),
			RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled }
		);
		[[maybe_unused]] const auto second = builder.import(
			"c",
			makeImage(),
			RestingState { vk::ImageLayout::eColorAttachmentOptimal, Access::eColorWrite }
		);

		EXPECT_EQ(decl.resources.size(), 2uLL);
		ASSERT_EQ(decl.diagnostics.size(), 1uLL);
		EXPECT_EQ(engine::diag::formatCode(decl.diagnostics[0].code()->code), "RG0021");
	}

	TEST(CompileFront, InterleavedBlockWritesAreRG0022) {
		auto registry = BlockRegistry {};
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("a", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("a"));
				const auto color = builder_.resource("c", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("a1").in(slot("depth")).writes(color, Access::eColorWrite);
				builder_.pass<NoBody>("a3").in(slot("post")).writes(color, Access::eColorWrite);
			})).has_value()
		);
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("b", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("b"));
				const auto color = builder_.resource("c", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("b2").in(slot("lighting")).writes(color, Access::eColorWrite);
			})).has_value()
		);
		const auto shape = Shape { "forward", { slot("depth"), slot("lighting"), slot("post") } };

		const auto graph = expand(shape, registry, FeatureSet { feature("a"), feature("b") });

		ASSERT_TRUE(graph.has_value());
		EXPECT_TRUE(hasCode(validate(*graph), "write-against-slot-order"));
	}

	TEST(CompileFront, ReadPlacedAfterNextWriterIsRG0022) {
		auto registry = BlockRegistry {};
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("a", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("a"));
				const auto color = builder_.resource("c", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("write1").in(slot("depth")).writes(color, Access::eColorWrite);
				builder_.pass<NoBody>("read").in(slot("post")).reads(color, Access::eSampled);
			})).has_value()
		);
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("b", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("b"));
				const auto color = builder_.resource("c", makeImage(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("write2").in(slot("lighting")).writes(color, Access::eColorWrite);
			})).has_value()
		);
		const auto shape = Shape { "forward", { slot("depth"), slot("lighting"), slot("post") } };

		const auto graph = expand(shape, registry, FeatureSet { feature("a"), feature("b") });

		ASSERT_TRUE(graph.has_value());
		EXPECT_TRUE(hasCode(validate(*graph), "write-against-slot-order"));
	}

	TEST(CompileFront, VersionZeroReadPlacedAfterFirstWriterIsRG0022) {
		auto registry = BlockRegistry {};
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("a", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("a"));
				const auto color = builder_.resource("c", makeImage(), Lifetime::ePersistent, Unwritten::eClear);
				builder_.pass<NoBody>("read").in(slot("post")).reads(color, Access::eSampled);
				builder_.pass<NoBody>("write").in(slot("lighting")).writes(color, Access::eColorWrite);
			})).has_value()
		);
		const auto shape = Shape { "forward", { slot("lighting"), slot("post") } };

		const auto graph = expand(shape, registry, FeatureSet { feature("a") });

		ASSERT_TRUE(graph.has_value());
		EXPECT_TRUE(hasCode(validate(*graph), "write-against-slot-order"));
	}
}
