#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/GpuTest.hpp"

import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.Types;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::accel;

namespace hg::test::gpu {
	namespace {
		[[nodiscard]] Opt<String> readShader(const StringView include_) {
			const auto base = std::filesystem::path { HG_TEST_SHADER_ROOT }.lexically_normal();
			const auto name = std::filesystem::path { String { include_ } };
			const auto candidate = (base / name).lexically_normal();
			const auto relative = candidate.lexically_relative(base);
			if (name.is_absolute() || relative.empty() || *relative.begin() == "..") {
				return None;
			}

			std::ifstream in { candidate, std::ios::binary };
			if (not in) {
				return None;
			}

			std::stringstream text;
			text << in.rdbuf();
			return SomeVal<String>(text.str());
		}

		class VkPipelineBackendGpu :
			public GpuTest {};
	}

	TEST_F(VkPipelineBackendGpu, CreatesLutPipeline) {
		const render::graph::ShaderReader reader { readShader };
		const auto effect = render::graph::makeBrdfLutEffect(reader);
		ASSERT_NE(effect, nullptr);

		const FixedState state { .colorFormats = { graphics::TextureFormat::eR16G16Sfloat } };
		VkPipelineBackend backend {};
		const BackendRequest request { .effect = effect, .state = state };
		EXPECT_NE(backend.create(request), nullptr);
	}

	TEST_F(VkPipelineBackendGpu, InitialisedOnlyAfterFirstUse) {
		const render::graph::ShaderReader reader { readShader };
		const auto effect = render::graph::makeBrdfLutEffect(reader);
		ASSERT_NE(effect, nullptr);

		const FixedState state { .colorFormats = { graphics::TextureFormat::eR16G16Sfloat } };
		VkPipelineBackend backend {};
		EXPECT_FALSE(backend.initialised());
		EXPECT_NE(backend.create(BackendRequest { .effect = effect, .state = state }), nullptr);
		EXPECT_TRUE(backend.initialised());

		VkPipelineBackend viaBlob {};
		std::ignore = viaBlob.driverBlob();
		EXPECT_TRUE(viaBlob.initialised());
	}

	TEST_F(VkPipelineBackendGpu, ShaderKeyStableAfterCreate) {
		const render::graph::ShaderReader reader { readShader };
		const auto effect = render::graph::makeBrdfLutEffect(reader);
		ASSERT_NE(effect, nullptr);

		const FixedState state { .colorFormats = { graphics::TextureFormat::eR16G16Sfloat } };
		VkPipelineBackend backend {};
		const BackendRequest request { .effect = effect, .state = state };

		const auto before = backend.shaderKeyOf(request);
		ASSERT_TRUE(before.has_value());
		EXPECT_FALSE(before->stages.empty());

		ASSERT_NE(backend.create(request), nullptr);
		const auto after = backend.shaderKeyOf(request);
		ASSERT_TRUE(after.has_value());
		EXPECT_EQ(*before, *after);
	}

	TEST_F(VkPipelineBackendGpu, MissBuildsFromCapturedArtifact) {
		const render::graph::ShaderReader reader { readShader };
		const auto effect = render::graph::makeBrdfLutEffect(reader);
		ASSERT_NE(effect, nullptr);

		const FixedState state { .colorFormats = { graphics::TextureFormat::eR16G16Sfloat } };
		VkPipelineBackend backend {};
		PipelineArtifact capture {};
		const BackendRequest request { .effect = effect, .state = state, .capture = &capture };

		EXPECT_NE(backend.create(request), nullptr);
		EXPECT_TRUE(isValidArtifact(capture));
		EXPECT_EQ(capture.stages.size(), 2uLL);
	}

	namespace {
		/** Captures the build-tier artifact of the LUT effect, then builds from `corrupt_(artifact)` as a hit. */
		template <class Fn>
		void expectFallback(const render::graph::EffectRef& effect_, Fn&& corrupt_, const bool hitUsable_) {
			const FixedState state { .colorFormats = { graphics::TextureFormat::eR16G16Sfloat } };
			VkPipelineBackend backend {};
			PipelineArtifact stored {};
			ASSERT_NE(
				backend.create(BackendRequest { .effect = effect_, .state = state, .tier = lang::ir::Tier::eBuild, .capture = &stored }), nullptr
			);
			ASSERT_TRUE(isValidArtifact(stored));

			// a pristine artifact is used as is: nothing is captured
			PipelineArtifact capture {};
			EXPECT_NE(
				backend.create(BackendRequest { .effect = effect_, .state = state, .tier = lang::ir::Tier::eBuild, .hit = &stored, .capture = &capture }),
				nullptr
			);
			EXPECT_TRUE(capture.stages.empty());

			corrupt_(stored);
			EXPECT_NE(
				backend.create(BackendRequest { .effect = effect_, .state = state, .tier = lang::ir::Tier::eBuild, .hit = &stored, .capture = &capture }),
				nullptr
			);
			EXPECT_EQ(capture.stages.empty(), hitUsable_);
			EXPECT_TRUE(hitUsable_ || isValidArtifact(capture));
		}
	}

	TEST_F(VkPipelineBackendGpu, HitBuildsWithoutCompose) {
		const render::graph::ShaderReader reader { readShader };
		const auto effect = render::graph::makeBrdfLutEffect(reader);
		ASSERT_NE(effect, nullptr);
		expectFallback(effect, [](ref<PipelineArtifact>) {}, true);
	}

	TEST_F(VkPipelineBackendGpu, CorruptedSpirvFallsBackToFullCompile) {
		const render::graph::ShaderReader reader { readShader };
		const auto effect = render::graph::makeBrdfLutEffect(reader);
		ASSERT_NE(effect, nullptr);
		// passes the loader shape rules (magic, length), fails spirv-val
		expectFallback(effect, [](ref<PipelineArtifact> a_) { a_.stages.front()[1] = 0uL; }, false);
	}

	TEST_F(VkPipelineBackendGpu, StageFlagMismatchFallsBackToFullCompile) {
		const render::graph::ShaderReader reader { readShader };
		const auto effect = render::graph::makeBrdfLutEffect(reader);
		ASSERT_NE(effect, nullptr);
		// shape check passes (flags untouched), the entry points no longer match their stage flags
		expectFallback(effect, [](ref<PipelineArtifact> a_) { std::swap(a_.stages.front(), a_.stages.back()); }, false);
	}
}
