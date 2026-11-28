#include "../pch.h"

/**/

#include "../Harness/FunctionTier.hpp"
#include "../Harness/GpuTest.hpp"

import Engine.Common;
import std;

using namespace hg::test::gpu;
using namespace hg;

namespace {
	class PipelineRendering :
		public GpuTest {};
}

TEST_F(PipelineRendering, PipelineWithoutRenderPassDraws) {

	const auto report = runFunction(
		device(),
		FunctionTestDesc {
			.name = "PipelineRendering.PipelineWithoutRenderPassDraws",
			.fragmentAsl = R"(
@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	color = f32vec4(frag_coord.x, frag_coord.y, 0.0, 1.0);
}
)",
			.extent = math::uivec2 { 16uL, 8uL },
			.expected = [](const u32 x_, const u32 y_) {
				return math::fvec4 { static_cast<f32>(x_) + 0.5F, static_cast<f32>(y_) + 0.5F, 0.F, 1.F };
			},
			.inputs = [](const u32 x_, const u32 y_) { return "x=" + std::to_string(x_) + " y=" + std::to_string(y_); },
			.dynamicRendering = true
		}
	);

	EXPECT_TRUE(report.passed()) << report.text();
}

TEST_F(PipelineRendering, TwoViewDrawWritesBothLayers) {

	const auto report = runFunction(
		device(),
		FunctionTestDesc {
			.name = "PipelineRendering.TwoViewDrawWritesBothLayers",
			.fragmentAsl = R"(
@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	color = f32vec4(0.25, 0.5, 0.75, 1.0);
}
)",
			.extent = math::uivec2 { 8uL, 8uL },
			.expected = [](const u32, const u32) { return math::fvec4 { 0.25F, 0.5F, 0.75F, 1.F }; },
			.inputs = [](const u32 x_, const u32 y_) { return "x=" + std::to_string(x_) + " y=" + std::to_string(y_); },
			.dynamicRendering = true,
			.viewMask = 0b11uL
		}
	);

	EXPECT_TRUE(report.passed()) << report.text();
	EXPECT_TRUE(validation().messages().empty());
}
