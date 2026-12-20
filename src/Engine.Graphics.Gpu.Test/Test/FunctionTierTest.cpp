#include "../pch.h"

/**/

#include <Engine.Common/String/Utf8String.hpp>

#include "../Harness/FunctionTarget.hpp"
#include "../Harness/FunctionTier.hpp"
#include "../Harness/GpuTest.hpp"

import std;

using namespace hg::test::gpu;
using namespace hg;

namespace {
	class FunctionTier :
		public GpuTest {
	protected:
		void runNonUniform(ref<const String> name_, ref<const String> type_);
	};

	const InputsAt describe = [](const u32 x_, const u32 y_) { return "x=" + std::to_string(x_) + " y=" + std::to_string(y_); };
}

void FunctionTier::runNonUniform(ref<const String> name_, ref<const String> type_) {
	// Exact raster: 1x1 f32 textures uploaded by exact clearColorImage, nearest filtering, sample_lod at lod 0, k / 4 exact in f32,
	// and an f32 target.
	auto colours = Vector<math::fvec4> {};
	for (auto k = 0uL; k < 4uL; ++k) {
		const auto f = static_cast<f32>(k) / 4.F;
		colours.push_back(math::fvec4 { f, 1.F - f, 0.25F, 1.F });
	}

	const auto report = runFunction(
		device(),
		FunctionTestDesc {
			.name = "FunctionTier." + name_,
			.fragmentAsl = "@input (mode = bind, id = \"gpu-test.textures\", class = texture) " + type_ + R"( textures;
@input (mode = bind, id = "gpu-test.sampler", class = sampler) sampler smp;
@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	let x = u32(frag_coord.x);
	let y = u32(frag_coord.y);
	let k = (x ^ y) & 3u;
	color = sample_lod(textures[nonuniform(k)], smp, f32vec2(0.5, 0.5), 0.0);
}
)",
			.extent = math::uivec2 { 32uL, 32uL },
			.expected = [colours](const u32 x_, const u32 y_) { return colours[(x_ ^ y_) & 3u]; },
			.inputs = describe,
			.contract = { { absEpsilon(0.F) } },
			.dynamicRendering = true,
			.textures = colours
		}
	);

	EXPECT_TRUE(report.passed()) << report.text();
}

TEST_F(FunctionTier, TexelCoordinates) {

	const auto report = runFunction(
		device(),
		FunctionTestDesc {
			.name = "FunctionTier.TexelCoordinates",
			.fragmentAsl = R"(
@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	color = f32vec4(frag_coord.x, frag_coord.y, 0.0, 1.0);
}
)",
			.extent = math::uivec2 { 33uL, 17uL },
			.expected = [](const u32 x_, const u32 y_) {
				return math::fvec4 { static_cast<f32>(x_) + 0.5F, static_cast<f32>(y_) + 0.5F, 0.F, 1.F };
			},
			.inputs = describe
		}
	);

	EXPECT_TRUE(report.passed()) << report.text();
}

TEST_F(FunctionTier, SamplesSingleTexture) {

	const auto colour = math::fvec4 { 0.25F, 0.5F, 0.75F, 1.F };
	const auto report = runFunction(
		device(),
		FunctionTestDesc {
			.name = "FunctionTier.SamplesSingleTexture",
			.fragmentAsl = R"(
@input (mode = bind, id = "gpu-test.textures", class = texture) texture2d tex;
@input (mode = bind, id = "gpu-test.sampler", class = sampler) sampler smp;
@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	color = sample_lod(tex, smp, f32vec2(0.5, 0.5), 0.0);
}
)",
			.extent = math::uivec2 { 8uL, 8uL },
			.expected = [colour](u32, u32) { return colour; },
			.inputs = describe,
			.contract = { { absEpsilon(0.F) } },
			.dynamicRendering = true,
			.textures = { colour }
		}
	);

	EXPECT_TRUE(report.passed()) << report.text();
}

TEST_F(FunctionTier, SamplerArrayWritesEveryElement) {

	const auto colour = math::fvec4 { 0.25F, 0.5F, 0.75F, 1.F };
	const auto report = runFunction(
		device(),
		FunctionTestDesc {
			.name = "FunctionTier.SamplerArrayWritesEveryElement",
			.fragmentAsl = R"(
@input (mode = bind, id = "gpu-test.textures", class = texture) texture2d tex;
@input (mode = bind, id = "gpu-test.sampler", class = sampler) sampler[4] smp;
@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	let k = (u32(frag_coord.x) ^ u32(frag_coord.y)) & 3u;
	color = sample_lod(tex, smp[nonuniform(k)], f32vec2(0.5, 0.5), 0.0);
}
)",
			.extent = math::uivec2 { 8uL, 8uL },
			.expected = [colour](u32, u32) { return colour; },
			.inputs = describe,
			.contract = { { absEpsilon(0.F) } },
			.dynamicRendering = true,
			.textures = { colour }
		}
	);

	EXPECT_TRUE(report.passed()) << report.text();
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(FunctionTier, NonUniformSizedTextureArray) {
	runNonUniform("NonUniformSizedTextureArray", "texture2d[4]");
}

TEST_F(FunctionTier, NonUniformRuntimeTextureArray) {
	// The runtime bound is 4, so the 4 textures fill it exactly.
	runNonUniform("NonUniformRuntimeTextureArray", "texture2d[]");
}

TEST_F(FunctionTier, UnwrittenTargetFails) {

	// Writing the sentinel looks like no write at all; `discard` would need the demote-to-helper device feature.

	const auto report = runFunction(
		device(),
		FunctionTestDesc {
			.name = "FunctionTier.UnwrittenTargetFails",
			.fragmentAsl = R"(
@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	color = f32vec4(-4096.0);
}
)",
			.expected = [](u32, u32) { return math::fvec4 { sentinel }; },
			.inputs = describe
		}
	);

	EXPECT_FALSE(report.passed());
	const auto ran = std::ranges::find(report.checks, String { "gpu-ran" }, &CheckResult::name);
	ASSERT_NE(ran, report.checks.end());
	EXPECT_FALSE(ran->passed);
}

TEST_F(FunctionTier, WrongExpectationReports) {

	const auto report = runFunction(
		device(),
		FunctionTestDesc {
			.name = "FunctionTier.WrongExpectationReports",
			.fragmentAsl = R"(
@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	color = f32vec4(0.5);
}
)",
			.expected = [](u32, u32) { return math::fvec4 { 0.25F }; },
			.inputs = describe
		}
	);

	EXPECT_FALSE(report.passed());
	const auto abs = std::ranges::find_if(report.checks, [](const auto& c_) { return not c_.passed; });
	ASSERT_NE(abs, report.checks.end());
	EXPECT_EQ(abs->failing, 1024u);
	EXPECT_NE(report.text().find("(0, 0) x=0 y=0"), String::npos) << report.text();
}

TEST_F(FunctionTier, CompileErrorReports) {

	const auto report = runFunction(
		device(),
		FunctionTestDesc {
			.name = "FunctionTier.CompileErrorReports",
			.fragmentAsl = R"(
@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	color = true;
}
)",
			.expected = [](u32, u32) { return math::fvec4 { 0.F }; },
			.inputs = describe
		}
	);

	EXPECT_FALSE(report.passed());
	EXPECT_NE(report.text().find("error[ASL0033]"), String::npos) << report.text();
}

TEST_F(FunctionTier, IncludeOutsideRootFails) {

	// Both name the repository's CMakeLists.txt, which exists, so only the root guard can reject them.
	const auto root = std::filesystem::path { HG_TEST_SHADER_ROOT };
	const auto outside = toByteString(toUtf8(root.parent_path().parent_path() / "CMakeLists.txt").value());
	ASSERT_TRUE(std::filesystem::exists(pathFromUtf8(fromByteString(outside).value()).value())) << outside;

	for (const auto& include : { String { "../../CMakeLists.txt" }, outside }) {
		ASSERT_TRUE(std::filesystem::exists(root / pathFromUtf8(fromByteString(include).value()).value())) << include;

		const String fragment = "#include <" + include + ">\n"
			R"(@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	color = f32vec4(0.0);
}
)";

		const auto report = runFunction(
			device(),
			FunctionTestDesc {
				.name = "FunctionTier.IncludeOutsideRootFails",
				.fragmentAsl = fragment,
				.extent = math::uivec2 { 4uL, 4uL },
				.expected = [](u32, u32) { return math::fvec4 { 0.F }; },
				.inputs = describe
			}
		);

		EXPECT_FALSE(report.passed()) << include;
		EXPECT_NE(report.text().find("unknown include '" + include + "'"), String::npos) << report.text();
	}
}

TEST_F(FunctionTier, IncludeNonAsciiNameResolvesUnderRoot) {
	// The include is UTF-8 bytes; resolving it as ANSI text would look for a different file name.
	const auto file = std::filesystem::path { HG_TEST_SHADER_ROOT } / pathFromUtf8(u8"\u00e9-include.asl").value();
	{
		std::ofstream out { file, std::ios::binary };
		ASSERT_TRUE(out.is_open());
	}

	const String fragment = "#include <\xC3\xA9-include.asl>\n"
		R"(@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	color = f32vec4(0.0);
}
)";

	const auto report = runFunction(
		device(),
		FunctionTestDesc {
			.name = "FunctionTier.IncludeNonAsciiNameResolvesUnderRoot",
			.fragmentAsl = fragment,
			.extent = math::uivec2 { 4uL, 4uL },
			.expected = [](u32, u32) { return math::fvec4 { 0.F }; },
			.inputs = describe
		}
	);

	std::filesystem::remove(file);

	EXPECT_EQ(report.text().find("unknown include"), String::npos) << report.text();
	EXPECT_TRUE(report.passed()) << report.text();
}
