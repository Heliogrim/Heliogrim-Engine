#include "pch.h"

/**/

#include "IrSpirvText.hpp"
#include "IrWording.hpp"

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel::lang;
using namespace hg;

namespace AccelLang {
	namespace {
		[[nodiscard]] Opt<String> noIncludes(StringView) {
			return None;
		}

		[[nodiscard]] Result<Module, Diagnostics> parse(StringView source_, EntryKind entry_ = EntryKind::eCompute) {
			return parseModule("M", source_, entry_, ModuleResolver { noIncludes });
		}

		[[nodiscard]] Module parseOk(StringView source_, EntryKind entry_ = EntryKind::eCompute) {
			auto res = parse(source_, entry_);
			EXPECT_TRUE(res.has_value()) << (res.has_value() || res.error().empty() ? "" : res.error().front().message());
			return res.has_value() ? std::move(res).value() : Module {};
		}

		[[nodiscard]] String errorOf(StringView source_, EntryKind entry_ = EntryKind::eCompute) {
			auto res = parse(source_, entry_);
			if (!res.has_value() && !res.error().empty()) {
				AccelLang::expectWording(res.error().front());
			}
			return res.has_value() || res.error().empty() ? String {} : res.error().front().message();
		}

		[[nodiscard]] Diagnostic firstError(StringView source_) {
			auto res = parse(source_);
			if (res.has_value() || res.error().empty()) {
				ADD_FAILURE() << "no error";
				return {};
			}
			return res.error().front();
		}

		/* `span_` is in "M" and covers the first occurrence of `text_` in `source_` */
		void expectCovers(const engine::diag::Location& at_, StringView source_, StringView text_) {
			const auto* span = std::get_if<engine::diag::SourceSpan>(&at_);
			ASSERT_NE(span, nullptr);
			const auto pos = source_.find(text_);
			ASSERT_NE(pos, StringView::npos);
			EXPECT_LE(span->begin, pos);
			EXPECT_GE(span->end, pos + text_.size());
			EXPECT_LT(span->end - span->begin, text_.size() + 2uz) << "span wider than the text";
		}

		[[nodiscard]] String emitGlsl(ref<Module> mod_) {
			return spirvTextOf(mod_);
		}

		constexpr auto buffer = "@input (mode = bind, id = \"buf\", class = storage, access = read_write) block buf { u32[] data; };\n";
		constexpr auto image = "@input (mode = bind, id = \"img\", class = image, access = read) image2d<rgba16f> img;\n";
	}

	TEST(ComputeTest, ParsesLocalSize) {
		const auto mod = parseOk("@compute (local_size = [8, 4, 2])\nfn main() {}\n");
		EXPECT_EQ(mod.attributes.localSize, (std::array<u32, 3> { 8u, 4u, 2u }));
		EXPECT_EQ(parseOk("fn main() {}\n").attributes.localSize, (std::array<u32, 3> { 1u, 1u, 1u }));
	}

	TEST(ComputeTest, LocalSizeOnFragmentIsDiagnostic) {
		EXPECT_FALSE(errorOf("@compute (local_size = [8, 8, 1])\nfn main() {}\n", EntryKind::eFragment).empty());
	}

	TEST(ComputeTest, WorkgroupVariableEmitsShared) {
		auto mod = parseOk(
			"workgroup tile: f32[64];\n@compute (local_size = [64, 1, 1])\nfn main() {\n\ttile[local_invocation_index] = 1.0;\n}\n"
		);
		const auto glsl = emitGlsl(mod);
		EXPECT_TRUE(glsl.contains("Workgroup")) << glsl;
		EXPECT_TRUE(glsl.contains("LocalSize 64 1 1")) << glsl;
	}

	TEST(ComputeTest, BarrierInFragmentIsDiagnostic) {
		EXPECT_FALSE(errorOf("fn main() {\n\tbarrier();\n}\n", EntryKind::eFragment).empty());
	}

	TEST(ComputeTest, ImageStoreNeedsWriteAccess) {
		const auto store = "fn main() {\n\timage_store(img, s32vec2(0, 0), f32vec4(1.0));\n}\n";
		EXPECT_FALSE(errorOf(String { image } + store).empty());
		const auto writable = String {
			"@input (mode = bind, id = \"img\", class = image, access = write) image2d<rgba16f> img;\n"
		} + store;
		EXPECT_EQ(errorOf(writable), "") << errorOf(writable);
	}

	TEST(ComputeTest, AtomicNeedsMutablePlace) {
		EXPECT_EQ(errorOf(String { buffer } + "fn main() {\n\tlet old = atomic_add(buf.data[0], 1u);\n}\n"), "");
		EXPECT_FALSE(errorOf("fn main() {\n\tlet old = atomic_add(1u, 1u);\n}\n").empty());
	}

	TEST(ComputeTest, BarrierUnderInvocationIdBranchIsError) {
		const auto message = errorOf("fn main() {\n\tif (local_invocation_id.x > 3u) {\n\t\tbarrier();\n\t}\n}\n");
		EXPECT_EQ(
			message,
			"'barrier' needs every invocation of a group together but runs under a condition that can differ between invocations"
		);
	}

	TEST(ComputeTest, BarrierUnderDivergenceLabelsCondition) {
		constexpr StringView source = "fn main() {\n\tif (local_invocation_id.x > 3u) {\n\t\tbarrier();\n\t}\n}\n";
		const auto d = firstError(source);
		ASSERT_FALSE(d.empty());
		const auto* primary = std::get_if<engine::diag::SourceSpan>(&d.primary());
		ASSERT_NE(primary, nullptr);
		EXPECT_EQ(primary->begin, source.find("barrier"));
		ASSERT_EQ(d.labels().size(), 1uz);
		EXPECT_EQ(d.labels().front().message, "this condition can differ between invocations");
		expectCovers(d.labels().front().at, source, "local_invocation_id.x > 3u");
	}

	TEST(ComputeTest, BarrierViaCallLabelsCallerCondition) {
		constexpr StringView source = "fn sync() {\n\tbarrier();\n}\nfn main() {\n\tif (local_invocation_id.x == 0u) {\n\t\tsync();\n\t}\n}\n";
		const auto d = firstError(source);
		ASSERT_FALSE(d.empty());
		ASSERT_EQ(d.labels().size(), 1uz);
		EXPECT_EQ(d.labels().front().message, "this condition can differ between invocations");
		expectCovers(d.labels().front().at, source, "local_invocation_id.x == 0u");
	}

	TEST(ComputeTest, BarrierUnderWritableStorageConditionIsError) {
		const String source = String { buffer } + "fn main() {\n\tif (buf.data[0] > 3u) {\n\t\tbarrier();\n\t}\n}\n";
		EXPECT_EQ(
			errorOf(source),
			"'barrier' needs every invocation of a group together but runs under a condition that can differ between invocations"
		);
	}

	TEST(ComputeTest, BarrierUnderReadOnlyStorageConditionIsValid) {
		const String source =
			"@input (mode = bind, id = \"buf\", class = storage, access = read) block buf { u32[] data; };\n"
			"fn main() {\n\tif (buf.data[0] > 3u) {\n\t\tbarrier();\n\t}\n}\n";
		EXPECT_EQ(errorOf(source), "");
	}

	TEST(ComputeTest, BarrierUnderWorkgroupIdBranchIsValid) {
		EXPECT_EQ(errorOf("fn main() {\n\tif (workgroup_id.x > 3u) {\n\t\tbarrier();\n\t}\n}\n"), "");
	}

	TEST(ComputeTest, BarrierAfterDivergentReturnIsError) {
		const auto message = errorOf("fn main() {\n\tif (local_invocation_id.x > 3u) {\n\t\treturn;\n\t}\n\tbarrier();\n}\n");
		EXPECT_EQ(
			message,
			"'barrier' needs every invocation of a group together but runs under a condition that can differ between invocations"
		);
	}

	TEST(ComputeTest, MemoryBarrierUnderDivergenceIsError) {
		const auto message = errorOf("fn main() {\n\tif (local_invocation_id.x > 3u) {\n\t\tmemory_barrier_shared();\n\t}\n}\n");
		EXPECT_EQ(
			message,
			"'memory_barrier_shared' needs every invocation of a group together but runs under a condition that can differ between invocations"
		);
	}

	TEST(ComputeTest, AtomicOnLocalIsRejected) {
		const auto message = errorOf("fn main() {\n\tlet x: u32 = 0u;\n\tlet old = atomic_add(x, 1u);\n}\n");
		EXPECT_EQ(message, "'atomic_add' needs a storage buffer or workgroup variable, got local 'x'");
	}

	TEST(ComputeTest, AtomicOnWorkgroupAndStorageIsAccepted) {
		EXPECT_EQ(errorOf("workgroup counter: u32;\nfn main() {\n\tlet old = atomic_add(counter, 1u);\n}\n"), "");
		EXPECT_EQ(errorOf(String { buffer } + "fn main() {\n\tlet old = atomic_add(buf.data[1], 1u);\n}\n"), "");
	}

	/* `let c = img` is itself an opaque escape (ASL0081), but the store through the local is still diagnosed after it */
	TEST(ComputeTest, ImageStoreOnNonImageIsRejected) {
		const auto writable = String { "@input (mode = bind, id = \"img\", class = image, access = write) image2d<rgba16f> img;\n" };
		const auto res = parse(writable + "fn main() {\n\tlet c = img;\n\timage_store(c, s32vec2(0, 0), f32vec4(1.0));\n}\n");
		ASSERT_FALSE(res.has_value());
		const auto found = std::ranges::find(res.error(), "not-storage-resource", [](const auto& d) { return d.code()->key; });
		ASSERT_NE(found, res.error().end());
		EXPECT_EQ(found->message(), "'image_store' needs a storage image variable, got local 'c'");
	}

	TEST(ComputeTest, ImageStoreOnNonImageHasItsCode) {
		const auto writable = String { "@input (mode = bind, id = \"img\", class = image, access = write) image2d<rgba16f> img;\n" };
		const auto res = parse(writable + "fn main() {\n\tlet c = img;\n\timage_store(c, s32vec2(0, 0), f32vec4(1.0));\n}\n");
		ASSERT_FALSE(res.has_value());
		ASSERT_FALSE(res.error().empty());
		EXPECT_TRUE(std::ranges::any_of(res.error(), [](const auto& d) { return d.code()->key == "not-storage-resource"; }));
	}

	TEST(ComputeTest, UnsizedPushConstantHasItsCode) {
		const auto mod = parseOk("@input (mode = bind, id = \"p\", class = push) block p { u32 count; f32[] items; };\nfn main() {}\n");
		const auto res = spirvOf(mod);
		ASSERT_FALSE(res.diagnostics.empty());
		EXPECT_EQ(res.diagnostics.front().code()->key, "invalid-push-constant-type");
	}

	TEST(ComputeTest, AtomicThroughParameterIsRejected) {
		const auto message = errorOf("fn bump(x: &mut u32) {\n\tatomic_add(x, 1u);\n}\nfn main() {}\n");
		EXPECT_EQ(message, "'atomic_add' cannot act through parameter 'x'");
	}

	TEST(ComputeTest, AtomicThroughAliasResolvesRoot) {
		EXPECT_EQ(errorOf(String { buffer } + "fn main() {\n\tlet l = &mut buf.data[0];\n\tatomic_add(l, 1u);\n}\n"), "");
		EXPECT_EQ(
			errorOf("fn main() {\n\tlet x: u32 = 0u;\n\tlet l = &mut x;\n\tatomic_add(l, 1u);\n}\n"),
			"'atomic_add' needs a storage buffer or workgroup variable, got local 'x'"
		);
	}

	TEST(ComputeTest, AtomicThroughAliasOfAliasResolvesRoot) {
		EXPECT_EQ(
			errorOf(String { buffer } + "fn main() {\n\tlet l = &mut buf.data[0];\n\tlet f = &mut l.x;\n\tatomic_add(f, 1u);\n}\n"),
			""
		);
	}

	TEST(ComputeTest, AtomicWithDisjointFieldRead) {
		EXPECT_EQ(
			errorOf(
				"@input (mode = bind, id = \"buf\", class = storage, access = read_write) block buf { u32 counter; u32 step; };\n"
				"fn main() {\n\tatomic_add(buf.counter, buf.step);\n}\n"
			),
			""
		);
	}

	TEST(ComputeTest, AtomicAliasIgnoresShadowingLocal) {
		EXPECT_EQ(
			errorOf(
				"workgroup counter: u32;\nfn main() {\n\tlet l = &mut counter;\n\t{\n\t\tlet counter: u32 = 0u;\n\t\tatomic_add(l, 1u);\n\t}\n}\n"
			),
			""
		);
	}

	TEST(ComputeTest, StorageImageOutsideComputeIsDiagnostic) {
		const auto message = errorOf(String { image } + "fn main() {}\n", EntryKind::eFragment);
		EXPECT_EQ(message, "storage images require a compute module");
	}

	TEST(ComputeTest, BarrierInCalleeUnderDivergenceReportsChain) {
		const auto message = errorOf(
			"fn sync() {\n\tbarrier();\n}\nfn main() {\n\tif (local_invocation_id.x > 3u) {\n\t\tsync();\n\t}\n}\n"
		);
		EXPECT_TRUE(message.contains("(via sync)")) << message;
	}

	TEST(ComputeTest, DivergentBreakBeforeBarrierIsError) {
		const auto message = errorOf(
			"fn main() {\n\tfor (let i: u32 = 0u; i < 4u; i += 1u) {\n\t\tif (local_invocation_id.x > 3u) {\n\t\t\tbreak;\n\t\t}\n\t\tbarrier();\n\t}\n}\n"
		);
		EXPECT_TRUE(message.contains("'barrier' needs every invocation of a group")) << message;
	}

	TEST(ComputeTest, BarrierUnderSubgroupConditionIsError) {
		constexpr StringView source = "fn main() {\n\tif (subgroup_id == 0u) {\n\t\tbarrier();\n\t}\n}\n";
		const auto d = firstError(source);
		ASSERT_FALSE(d.empty());
		EXPECT_EQ(d.code()->key, "divergent-control");
		EXPECT_EQ(
			d.message(),
			"'barrier' needs every invocation of a group together but runs under a condition that is the same only within a subgroup"
		);
		ASSERT_EQ(d.labels().size(), 1uz);
		EXPECT_EQ(d.labels().front().message, "this condition is the same only within a subgroup");
		expectCovers(d.labels().front().at, source, "subgroup_id == 0u");
	}

	TEST(ComputeTest, BarrierViaCallUnderSubgroupConditionNamesTheCaller) {
		constexpr StringView source = "fn sync() {\n\tbarrier();\n}\nfn main() {\n\tif (subgroup_id == 0u) {\n\t\tsync();\n\t}\n}\n";
		const auto d = firstError(source);
		ASSERT_FALSE(d.empty());
		EXPECT_EQ(
			d.message(),
			"'barrier' needs every invocation of a group together but runs under a condition that is the same only within a subgroup"
			" (via sync)"
		);
		ASSERT_EQ(d.labels().size(), 1uz);
		EXPECT_EQ(d.labels().front().message, "this condition is the same only within a subgroup");
		expectCovers(d.labels().front().at, source, "subgroup_id == 0u");
	}

	/* the callee's own lane condition is weaker than the subgroup condition around the call */
	TEST(ComputeTest, LaneConditionInCalleeUnderSubgroupCallWins) {
		constexpr StringView source =
			"fn sync() {\n\tif (local_invocation_id.x == 0u) {\n\t\tbarrier();\n\t}\n}\n"
			"fn main() {\n\tif (subgroup_id == 0u) {\n\t\tsync();\n\t}\n}\n";
		const auto res = parse(source);
		ASSERT_FALSE(res.has_value());
		for (const auto& d : res.error()) {
			EXPECT_TRUE(d.message().contains("can differ between invocations")) << d.message();
			ASSERT_EQ(d.labels().size(), 1uz);
			expectCovers(d.labels().front().at, source, "local_invocation_id.x == 0u");
		}
	}

	TEST(ComputeTest, BarrierUnderSubgroupSizeIsValid) {
		const auto res = parse("fn main() {\n\tif (subgroup_size >= 32u) {\n\t\tbarrier();\n\t}\n}\n");
		ASSERT_TRUE(res.has_value()) << res.error().front().message();
		EXPECT_TRUE(res->warnings.empty());
	}

	TEST(ComputeTest, BareSubgroupCountSuggestsTheVariable) {
		const auto d = firstError("fn main() {\n\tlet n = subgroup_count;\n}\n");
		ASSERT_FALSE(d.empty());
		EXPECT_EQ(d.code()->key, "unknown-name");
		ASSERT_EQ(d.notes().size(), 1uz);
		EXPECT_EQ(d.notes().front(), "did you mean 'num_subgroups'?");
	}

	TEST(VariantKeyTest, LocalSizeChangesKey) {
		const auto a = parseOk("@compute (local_size = [8, 8, 1])\nfn main() {}\n");
		const auto b = parseOk("@compute (local_size = [16, 8, 1])\nfn main() {}\n");
		EXPECT_NE(contentHash(a), contentHash(b));
		EXPECT_NE(makeVariantKey(a, {}, {}), makeVariantKey(b, {}, {}));
	}

	TEST(FragmentTest, EarlyFragmentTestsEmitted) {
		auto mod = parseOk("@fragment (early_fragment_tests = true)\nfn main() {}\n", EntryKind::eFragment);
		EXPECT_TRUE(mod.attributes.earlyFragmentTests);
		EXPECT_TRUE(emitGlsl(mod).contains("EarlyFragmentTests"));
	}

	TEST(FragmentTest, EarlyFragmentTestsOnComputeIsDiagnostic) {
		const auto message = errorOf("@compute (local_size = [1, 1, 1], early_fragment_tests = true)\nfn main() {}\n");
		EXPECT_TRUE(message.contains("'early_fragment_tests' applies to '@fragment' only")) << message;
	}
}
