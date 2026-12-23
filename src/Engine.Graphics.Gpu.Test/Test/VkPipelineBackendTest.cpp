#include "../pch.h"

/**/

#include <spdlog/spdlog.h>

/**/

#include <Engine.Common/String/Utf8String.hpp>
#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ComputeEffect.hpp"
#include "../Harness/GpuTest.hpp"

import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.Types;
import Engine.Logging;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::accel;

namespace hg::test::gpu {
	namespace {
		[[nodiscard]] std::string rejectionLog(ref<VkPipelineBackend> backend_, const StringView source_);

		[[nodiscard]] smr<const AccelerationPipeline> buildCompute(
			ref<VkPipelineBackend> backend_, const StringView source_, const ptr<PipelineArtifact> capture_ = nullptr
		);

		[[nodiscard]] Opt<String> readShader(const StringView include_) {
			const auto base = std::filesystem::path { HG_TEST_SHADER_ROOT }.lexically_normal();
			const auto nameText = fromByteString(include_);
			const auto namePath = nameText.has_value() ? pathFromUtf8(*nameText) : None;
			if (not namePath.has_value()) {
				return None;
			}

			const auto& name = *namePath;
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

	TEST_F(VkPipelineBackendGpu, ComputeMissBuildsAComputePipeline) {
		const auto state = FixedState {};
		VkPipelineBackend backend {};
		PipelineArtifact art {};
		const auto result = backend.create(
			BackendRequest { .effect = makeComputeEffect("smoke", smokeComputeSource), .state = state, .kind = PipelineKind::eCompute, .capture = &art }
		);
		ASSERT_NE(result, nullptr);
		const auto* const compute = Cast<VkComputePipeline>(result.get());
		ASSERT_NE(compute, nullptr);
		EXPECT_NE(compute->_vkPipe, nullptr);

		const auto& layout = compute->getBindingLayout();
		ASSERT_EQ(layout.groups.size(), 1uLL);
		ASSERT_EQ(layout.groups.front().elements.size(), 2uLL);
		// binding order is the compiler's choice: look the elements up by id
		const auto& elements = layout.groups.front().elements;
		const auto byId = [&](const StringView id_) {
			return std::ranges::find_if(elements, [&](const auto& e_) { return e_.id == id_; });
		};
		const auto dst = byId("dst");
		const auto src = byId("src");
		ASSERT_NE(dst, elements.end());
		ASSERT_NE(src, elements.end());
		EXPECT_EQ(dst->type, BindType::eStorageBuffer);
		EXPECT_EQ(src->type, BindType::eStorageBuffer);
		EXPECT_NE(layout.groups.front().drvAux, nullptr);
		EXPECT_EQ(layout.constants.size(), 1uLL);
		EXPECT_EQ(art.kind, PipelineKind::eCompute);
		EXPECT_EQ(art.flags, Vector<StageFlagBits> { StageFlagBits::eCompute });
	}

	TEST_F(VkPipelineBackendGpu, ComputeHitBuildsWithoutCompose) {
		const auto state = FixedState {};
		const auto effect = makeComputeEffect("smoke", smokeComputeSource);
		VkPipelineBackend first {};
		PipelineArtifact art {};
		ASSERT_NE(first.create(BackendRequest { .effect = effect, .state = state, .kind = PipelineKind::eCompute, .capture = &art }), nullptr);

		VkPipelineBackend second {};
		PipelineArtifact capture {};
		const auto result = second.create(
			BackendRequest { .effect = effect, .state = state, .kind = PipelineKind::eCompute, .hit = &art, .capture = &capture }
		);
		ASSERT_NE(result, nullptr);
		EXPECT_NE(Cast<VkComputePipeline>(result.get()), nullptr);
		EXPECT_TRUE(capture.stages.empty());
	}

	TEST_F(VkPipelineBackendGpu, ComputeShaderKeyIsStable) {
		const auto state = FixedState {};
		const auto effect = makeComputeEffect("smoke", smokeComputeSource);
		VkPipelineBackend backend {};
		const auto a = backend.shaderKeyOf(BackendRequest { .effect = effect, .state = state, .kind = PipelineKind::eCompute });
		const auto b = backend.shaderKeyOf(BackendRequest { .effect = effect, .state = state, .kind = PipelineKind::eCompute });
		ASSERT_TRUE(a.has_value() && b.has_value());
		EXPECT_EQ(*a, *b);

		const render::graph::ShaderReader reader { readShader };
		const auto lut = render::graph::makeBrdfLutEffect(reader);
		ASSERT_NE(lut, nullptr);
		const FixedState lutState { .colorFormats = { graphics::TextureFormat::eR16G16Sfloat } };
		const auto other = backend.shaderKeyOf(BackendRequest { .effect = lut, .state = lutState });
		ASSERT_TRUE(other.has_value());
		EXPECT_NE(*a, *other);
	}

	namespace {
		/** Samples nothing: loads one texel through the bindless array and writes it to a set-1 buffer. */
		constexpr StringView bindlessComputeSource =
			"@input (mode = bind, id = \"bindless.texture2d\", class = texture) texture2d[] textures;\n"
			"@input (mode = bind, id = \"bindless.sampler\", class = sampler) sampler[] samplers;\n"
			"@output (mode = bind, id = \"dst\", class = storage, access = write) block dst { u32[] values; };\n"
			"@compute (local_size = [64, 1, 1])\n"
			"fn main() {\n"
			"\tdst.values[0] = u32(texture_size(textures[0u], samplers[0u], 0).x);\n"
			"}\n";

		constexpr StringView largePushBindlessSource =
			"@input (mode = bind, id = \"bindless.texture2d\", class = texture) texture2d[] textures;\n"
			"@input (mode = bind, id = \"bindless.sampler\", class = sampler) sampler[] samplers;\n"
			"@output (mode = bind, id = \"dst\", class = storage, access = write) block dst { u32[] values; };\n"
			"@input (mode = bind, id = \"big\", class = push) block big { u32[18] data; };\n"
			"@compute (local_size = [64, 1, 1])\n"
			"fn main() {\n"
			"\tdst.values[0] = u32(texture_size(textures[0u], samplers[0u], 0).x) + big.data[17];\n"
			"}\n";

		constexpr StringView wrongDimBindlessSource =
			"@input (mode = bind, id = \"bindless.texturecube\", class = texture) texture2d[] textures;\n"
			"@input (mode = bind, id = \"bindless.sampler\", class = sampler) sampler[] samplers;\n"
			"@output (mode = bind, id = \"dst\", class = storage, access = write) block dst { u32[] values; };\n"
			"@compute (local_size = [64, 1, 1])\n"
			"fn main() {\n"
			"\tdst.values[0] = u32(texture_size(textures[0u], samplers[0u], 0).x);\n"
			"}\n";

		constexpr StringView wrongClassBindlessSource =
			"@input (mode = bind, id = \"bindless.sampler\", class = texture) texture2d[] textures;\n"
			"@input (mode = bind, id = \"smp\", class = sampler) sampler[] samplers;\n"
			"@output (mode = bind, id = \"dst\", class = storage, access = write) block dst { u32[] values; };\n"
			"@compute (local_size = [64, 1, 1])\n"
			"fn main() {\n"
			"\tdst.values[0] = u32(texture_size(textures[0u], samplers[0u], 0).x);\n"
			"}\n";
	}

	TEST_F(VkPipelineBackendGpu, BindlessArtifactUsesDeviceSetZero) {
		VkPipelineBackend backend {};
		PipelineArtifact art {};
		const auto result = buildCompute(backend, bindlessComputeSource, &art);
		ASSERT_NE(result, nullptr);
		const auto* const compute = Cast<VkComputePipeline>(result.get());
		ASSERT_NE(compute, nullptr);

		const auto& layout = compute->getBindingLayout();
		EXPECT_TRUE(layout.bindless);
		ASSERT_EQ(layout.groups.size(), 2uLL);

		const auto& set = device()->bindless();
		EXPECT_EQ(layout.groups[0].drvAux, static_cast<ptr<void>>(set.layout()));

		const auto& bounds = set.bounds();
		const std::array<u32, 5> counts {
			bounds.texture2D, bounds.texture2DArray, bounds.textureCube, bounds.texture3D, bounds.samplers
		};
		ASSERT_EQ(layout.groups[0].elements.size(), counts.size());
		for (auto i = 0uz; i < counts.size(); ++i) {
			EXPECT_EQ(layout.groups[0].elements[i].count, counts[i]);
		}

		ASSERT_EQ(layout.constants.size(), 1uLL);
		EXPECT_EQ(layout.constants.front().stages.unwrap, StageFlags { StageFlagBits::eAll }.unwrap);
		EXPECT_EQ(layout.constants.front().offset, 0uL);
		EXPECT_EQ(layout.constants.front().size, gpuDrivenPushSize);
	}

	TEST_F(VkPipelineBackendGpu, ReleasingBindlessPipelineKeepsSetLayout) {
		VkPipelineBackend backend {};
		auto first = buildCompute(backend, bindlessComputeSource);
		const auto second = buildCompute(backend, bindlessComputeSource);
		ASSERT_TRUE(first != nullptr && second != nullptr);
		first.reset();
		EXPECT_NE(buildCompute(backend, bindlessComputeSource), nullptr);

		const VkDevice vkDevice = device()->vkDevice();
		const VkDescriptorSetLayout setLayout = device()->bindless().layout();
		const VkPipelineLayoutCreateInfo info {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1uL, .pSetLayouts = &setLayout
		};
		VkPipelineLayout pipeLayout = nullptr;
		ASSERT_EQ(vkCreatePipelineLayout(vkDevice, &info, nullptr, &pipeLayout), VK_SUCCESS);
		vkDestroyPipelineLayout(vkDevice, pipeLayout, nullptr);
	}

	TEST_F(VkPipelineBackendGpu, BindlessArtifactRejectsLargePush) {
		VkPipelineBackend backend {};
		const auto log = rejectionLog(backend, largePushBindlessSource);
		EXPECT_TRUE(log.contains("a bindless layout holds")) << log;
	}

	TEST_F(VkPipelineBackendGpu, BindlessIdOfAnotherDimensionIsRejected) {
		VkPipelineBackend backend {};
		const auto log = rejectionLog(backend, wrongDimBindlessSource);
		EXPECT_TRUE(log.contains("is a bindless binding of class")) << log;
	}

	TEST_F(VkPipelineBackendGpu, BindlessIdOfAnotherClassIsRejected) {
		VkPipelineBackend backend {};
		const auto log = rejectionLog(backend, wrongClassBindlessSource);
		EXPECT_TRUE(log.contains("is a bindless binding of class")) << log;
	}

	TEST_F(VkPipelineBackendGpu, PlainArtifactLayoutUnchanged) {
		VkPipelineBackend backend {};
		const auto result = buildCompute(backend, smokeComputeSource);
		ASSERT_NE(result, nullptr);
		const auto& layout = Cast<VkComputePipeline>(result.get())->getBindingLayout();
		EXPECT_FALSE(layout.bindless);
		ASSERT_EQ(layout.groups.size(), 1uLL);
		ASSERT_EQ(layout.constants.size(), 1uLL);
		EXPECT_EQ(layout.constants.front().size, 4uL);
	}

	TEST_F(VkPipelineBackendGpu, WorkGraphKindCreatesNothing) {
		const auto state = FixedState {};
		const auto effect = makeComputeEffect("smoke", smokeComputeSource);
		VkPipelineBackend backend {};
		const BackendRequest request { .effect = effect, .state = state, .kind = PipelineKind::eWorkGraph };
		EXPECT_EQ(backend.create(request), nullptr);
		EXPECT_FALSE(backend.shaderKeyOf(request).has_value());
	}

	/**
	 * A stored artifact that passes `isValidArtifact` (so it reaches the compute `linkVk` shape check) but is not a
	 * compute pipeline is refused; the backend then composes in full, which the non-empty capture proves.
	 */
	TEST_F(VkPipelineBackendGpu, GraphicsArtifactForComputeKindIsRejected) {
		const render::graph::ShaderReader reader { readShader };
		const auto lut = render::graph::makeBrdfLutEffect(reader);
		ASSERT_NE(lut, nullptr);
		const FixedState lutState { .colorFormats = { graphics::TextureFormat::eR16G16Sfloat } };
		VkPipelineBackend backend {};
		PipelineArtifact graphics {};
		ASSERT_NE(backend.create(BackendRequest { .effect = lut, .state = lutState, .capture = &graphics }), nullptr);
		ASSERT_GE(graphics.stages.size(), 2uLL);

		const auto effect = makeComputeEffect("smoke", smokeComputeSource);
		ASSERT_NE(effect, nullptr);
		for (const auto* const stored : { &graphics }) {
			ASSERT_TRUE(isValidArtifact(*stored));
			const auto state = FixedState {};
			PipelineArtifact capture {};
			const auto result = backend.create(
				BackendRequest { .effect = effect, .state = state, .kind = PipelineKind::eCompute, .hit = stored, .capture = &capture }
			);
			EXPECT_NE(Cast<VkComputePipeline>(result.get()), nullptr);
			EXPECT_FALSE(capture.stages.empty());
		}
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

	namespace {
		/** header (28) + u64 payload size (8) + u64 payload hash (8) + Vulkan header up to the pipelineCacheUUID (16) */
		constexpr std::size_t uuidOffset = 28uz + 8uz + 8uz + 16uz;
		/** header (28) + u64 payload size (8) + u64 payload hash (8) */
		constexpr std::size_t payloadOffset = 28uz + 8uz + 8uz;

		/** Rewrites the payload hash so a payload edit reaches the Vulkan header checks, not the hash check. */
		void rehash(ref<Vector<u8>> blob_) {
			lang::ir::ContentHasher hasher {};
			for (auto i = payloadOffset; i < blob_.size(); ++i) {
				hasher.mix(blob_[i]);
			}

			std::memcpy(blob_.data() + payloadOffset - 8uz, &hasher.value, sizeof(u64));
		}

		[[nodiscard]] bool createsLut(ref<VkPipelineBackend> backend_, ptr<CreationFeedback> feedback_ = nullptr) {
			const render::graph::ShaderReader reader { readShader };
			const auto effect = render::graph::makeBrdfLutEffect(reader);
			const FixedState state { .colorFormats = { graphics::TextureFormat::eR16G16Sfloat } };
			return effect != nullptr && backend_.create(BackendRequest { .effect = effect, .state = state, .feedback = feedback_ }) != nullptr;
		}
	}

	TEST_F(VkPipelineBackendGpu, DriverBlobRoundTrips) {
		VkPipelineBackend backend {};
		CreationFeedback first {};
		ASSERT_TRUE(createsLut(backend, &first));

		const auto blob = backend.driverBlob();
		ASSERT_GT(blob.size(), uuidOffset);
		EXPECT_EQ(std::string_view(reinterpret_cast<const char*>(blob.data()), 4uz), "HGD1");
		EXPECT_FALSE(backend.driverFileName().empty());

		VkPipelineBackend reloaded { std::span<const u8> { blob } };
		CreationFeedback second {};
		EXPECT_TRUE(createsLut(reloaded, &second));
		if (not first.valid) {
			GTEST_SKIP() << "the driver reports no creation feedback";
		}

		EXPECT_TRUE(second.driverCacheHit);
	}

	TEST_F(VkPipelineBackendGpu, ForeignBlobStartsEmpty) {
		VkPipelineBackend backend {};
		CreationFeedback first {};
		ASSERT_TRUE(createsLut(backend, &first));
		const auto blob = backend.driverBlob();
		ASSERT_GT(blob.size(), uuidOffset);

		auto same = blob;
		rehash(same);
		ASSERT_EQ(same, blob) << "rehash must reproduce the stored hash";

		auto foreignDevice = blob;
		foreignDevice[uuidOffset] ^= 0xFFu;
		rehash(foreignDevice);
		const Vector<u8> tiny { 'H', 'G', 'D', '1', 0u };
		auto truncated = blob;
		truncated.resize(blob.size() - 1uz);

		auto flipped = blob;
		flipped[payloadOffset + 40uz] ^= 0xFFu;
		auto oversizedHeader = blob;
		// headerSize larger than the payload
		oversizedHeader[payloadOffset + 3uz] = 0x7Fu;
		rehash(oversizedHeader);

		for (const auto* bytes : std::initializer_list<const Vector<u8>*> { &foreignDevice, &tiny, &truncated, &flipped, &oversizedHeader }) {
			VkPipelineBackend reloaded { std::span<const u8> { *bytes } };
			CreationFeedback feedback {};
			EXPECT_TRUE(createsLut(reloaded, &feedback));
			if (first.valid) {
				EXPECT_FALSE(feedback.driverCacheHit);
			}
		}

		if (not first.valid) {
			GTEST_SKIP() << "the driver reports no creation feedback";
		}
	}

	TEST_F(VkPipelineBackendGpu, CreateAfterReleaseDoesNotCrash) {
		VkPipelineBackend backend {};
		ASSERT_TRUE(createsLut(backend));
		backend.release();
		EXPECT_TRUE(backend.driverBlob().empty());
		EXPECT_TRUE(createsLut(backend));
		EXPECT_TRUE(backend.driverBlob().empty());
	}

	TEST_F(VkPipelineBackendGpu, FeedbackReportsDuration) {
		const render::graph::ShaderReader reader { readShader };
		const auto effect = render::graph::makeBrdfLutEffect(reader);
		ASSERT_NE(effect, nullptr);

		const FixedState state { .colorFormats = { graphics::TextureFormat::eR16G16Sfloat } };
		VkPipelineBackend backend {};
		CreationFeedback feedback {};
		EXPECT_NE(backend.create(BackendRequest { .effect = effect, .state = state, .feedback = &feedback }), nullptr);
		EXPECT_GT(feedback.micros, 0uLL);
	}

	TEST_F(VkPipelineBackendGpu, DescriptorArrayLayoutHasItsCount) {
		const auto state = FixedState {};
		VkPipelineBackend backend {};
		// constant index only: no descriptor-indexing feature is needed for texture2d[4]
		const auto result = backend.create(
			BackendRequest {
				.effect = makeComputeEffect(
					"texture-array",
					"@input (mode = bind, id = \"textures\", class = texture) texture2d[4] textures;\n"
					"@input (mode = bind, id = \"smp\", class = sampler) sampler smp;\n"
					"@output (mode = bind, id = \"dst\", class = storage, access = write) block dst { f32[] values; };\n"
					"@compute (local_size = [1, 1, 1])\n"
					"fn main() {\n"
					"\tlet c = sample_lod(textures[2u], smp, f32vec2(0.5, 0.5), 0.0);\n"
					"\tdst.values[0] = c.x;\n"
					"}\n"
				),
				.state = state,
				.kind = PipelineKind::eCompute
			}
		);
		ASSERT_NE(result, nullptr);

		const auto& elements = result->getBindingLayout().groups.front().elements;
		const auto textures = std::ranges::find_if(elements, [](const auto& e_) { return e_.id == "textures"; });
		const auto sampler = std::ranges::find_if(elements, [](const auto& e_) { return e_.id == "smp"; });
		ASSERT_NE(textures, elements.end());
		ASSERT_NE(sampler, elements.end());
		EXPECT_EQ(textures->count, 4uL);
		EXPECT_EQ(sampler->count, 1uL);
	}

	TEST_F(VkPipelineBackendGpu, OverLimitDescriptorCountsFailCleanly) {
		const auto& limits = device()->vkPhysicalDevice().getProperties().limits;
		constexpr auto perArray = 1024uLL;
		const auto arrays = (static_cast<u64>(limits.maxPerStageDescriptorSampledImages) / perArray) + 1uLL;
		if (arrays > 64uLL) {
			GTEST_SKIP() << "the device limit needs " << arrays << " image arrays to exceed";
		}

		auto source = String {};
		auto body = String {};
		for (auto i = 0uLL; i < arrays; ++i) {
			const auto name = "t" + std::to_string(i);
			source += "@input (mode = bind, id = \"" + name + "\", class = texture) texture2d[1024] " + name + ";\n";
			body += "\tc = c + sample_lod(" + name + "[0u], smp, f32vec2(0.5, 0.5), 0.0);\n";
		}

		VkPipelineBackend backend {};
		const auto result = backend.create(
			BackendRequest {
				.effect = makeComputeEffect(
					"over-limit-arrays",
					source +
					"@input (mode = bind, id = \"smp\", class = sampler) sampler smp;\n"
					"@output (mode = bind, id = \"dst\", class = storage, access = write) block dst { f32[] values; };\n"
					"@compute (local_size = [1, 1, 1])\n"
					"fn main() {\n"
					"\tvar c = f32vec4(0.0);\n" + body +
					"\tdst.values[0] = c.x;\n"
					"}\n"
				),
				.state = FixedState {},
				.kind = PipelineKind::eCompute
			}
		);
		EXPECT_EQ(result, nullptr);
	}

	TEST_F(VkPipelineBackendGpu, RuntimeArrayPipelineHasCountZero) {
		const auto state = FixedState {};
		VkPipelineBackend backend {};
		// A runtime array declares RuntimeDescriptorArray and reports count 0; the validation capture fails the test if the feature is off.
		const auto result = backend.create(
			BackendRequest {
				.effect = makeComputeEffect(
					"texture-runtime-array",
					"@input (mode = bind, id = \"textures\", class = texture) texture2d[] textures;\n"
					"@input (mode = bind, id = \"smp\", class = sampler) sampler smp;\n"
					"@output (mode = bind, id = \"dst\", class = storage, access = write) block dst { f32[] values; };\n"
					"@compute (local_size = [1, 1, 1])\n"
					"fn main() {\n"
					"\tlet c = sample_lod(textures[2u], smp, f32vec2(0.5, 0.5), 0.0);\n"
					"\tdst.values[0] = c.x;\n"
					"}\n"
				),
				.state = state,
				.kind = PipelineKind::eCompute
			}
		);
		ASSERT_NE(result, nullptr);

		const auto& elements = result->getBindingLayout().groups.front().elements;
		const auto textures = std::ranges::find_if(elements, [](const auto& e_) { return e_.id == "textures"; });
		const auto sampler = std::ranges::find_if(elements, [](const auto& e_) { return e_.id == "smp"; });
		ASSERT_NE(textures, elements.end());
		ASSERT_NE(sampler, elements.end());
		EXPECT_EQ(textures->count, 0uL);
		EXPECT_EQ(sampler->count, 1uL);
	}
}

/**/

namespace hg::test::gpu {
	namespace {
		/** Builds `source_` and returns what the rejection logged; the sink binds stdout at setup, so the logger restarts. */
		[[nodiscard]] std::string rejectionLog(ref<VkPipelineBackend> backend_, const StringView source_) {
			Logger::destroy();
			::testing::internal::CaptureStdout();
			Logger::setup();

			EXPECT_EQ(buildCompute(backend_, source_), nullptr);

			Logger::destroy();
			// the logger is async and destroy() only releases it; shutdown() joins the worker after it wrote the queue
			spdlog::shutdown();
			auto log = ::testing::internal::GetCapturedStdout();
			Logger::setup();

			return log;
		}

		[[nodiscard]] smr<const AccelerationPipeline> buildCompute(
			ref<VkPipelineBackend> backend_, const StringView source_, const ptr<PipelineArtifact> capture_
		) {
			const auto state = FixedState {};
			return backend_.create(
				BackendRequest {
					.effect = makeComputeEffect("bindless", source_), .state = state, .kind = PipelineKind::eCompute, .capture = capture_
				}
			);
		}
	}
}
