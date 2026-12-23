#include "../pch.h"

/**/

#include <Engine.Common/Collection/Deque.hpp>
#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/FlatImage.hpp"
#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"
#include "../Harness/ParseStage.hpp"

import Engine.Accel.Command;
import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg;
using namespace hg::engine::accel;
using namespace hg::engine::graphics;
using namespace hg::engine::render::graph;
using namespace hg::test::gpu;

namespace {
	constexpr u32 benchWidth = 1920uL;
	constexpr u32 benchHeight = 1080uL;
	constexpr u64 benchBytes = static_cast<u64>(benchWidth) * benchHeight * 16uLL;
	constexpr u32 copyCount = 2uL;
	constexpr u32 bindingCount = BindlessSet::classCount;
	constexpr std::array optionNames { "uabSet", "arenaSet" };

	constexpr StringView coverSource = R"(
const POSITIONS: f32vec2[3] = f32vec2[3](
	f32vec2(-1.0, -1.0),
	f32vec2(3.0, -1.0),
	f32vec2(-1.0, 3.0)
);

fn main() {
	position = f32vec4(POSITIONS[vertex_index], 0.0, 1.0);
}
)";

	constexpr StringView sampleSource = R"(
@input (mode = bind, id = "bindless.texture2d", class = texture) texture2d[] textures;
@input (mode = bind, id = "bindless.sampler", class = sampler) sampler[] samplers;
@input (mode = bind, id = "block", class = push) block slots { u32[5] values; };
@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	let k = (u32(frag_coord.x) ^ u32(frag_coord.y)) & 3u;
	color = sample_lod(textures[nonuniform(slots.values[k])], samplers[slots.values[4u]], f32vec2(0.5, 0.5), 0.0);
}
)";

	constexpr std::array<std::array<f32, 4>, 4> colours { {
		{ 1.F, 0.F, 0.F, 1.F },
		{ 0.F, 1.F, 0.F, 1.F },
		{ 0.F, 0.F, 1.F, 1.F },
		{ 1.F, 1.F, 0.F, 1.F }
	} };

	struct Registration {
		u32 binding;
		u32 element;
		VkImageView view;
		VkSampler sampler;
	};

	struct RepeatStats {
		Vector<double> medians;
		double worstP95 = 0.;
		bool exact = false;
	};

	[[nodiscard]] double quantile(Vector<double> samples_, const double q_);

	[[nodiscard]] double spreadOf(ref<const Vector<double>> values_);
}

namespace hg::test::gpu {
	class BindlessBench :
		public ExecutorGpu {
	protected:
		/* A smoke run keeps validation on to catch errors; a timed run must not. */
		bool _smoke = std::getenv("HG_BINDLESS_BENCH_SMOKE") != nullptr;

	protected:
		[[nodiscard]] bool validated() const noexcept override {
			return _smoke;
		}
	};

	// Dev-only: measures the device bindless set (UAB) against per-frame-slot plain copies of it; run RelWithDebInfo.
	TEST_F(BindlessBench, DISABLED_UabSetAgainstArenaCopies) {
		const auto warmUp = _smoke ? 2uL : 50uL;
		const auto timedFrames = _smoke ? 4uL : 200uL;
		const auto repeats = _smoke ? 2uL : 9uL;

		const auto chain = device()->vkPhysicalDevice().getProperties2<vk::PhysicalDeviceProperties2, vk::PhysicalDeviceDriverProperties>();
		const auto& props = chain.get<vk::PhysicalDeviceProperties2>().properties;
		const auto& driverProps = chain.get<vk::PhysicalDeviceDriverProperties>();
		/* vk::to_string is trimmed by vkinc.hpp; same names, in VkPhysicalDeviceType order. */
		constexpr std::array deviceTypes { "Other", "IntegratedGpu", "DiscreteGpu", "VirtualGpu", "Cpu" };
		std::println(
			"[bench] device name={} type={} driver={} {}",
			props.deviceName.data(), deviceTypes[static_cast<size_t>(props.deviceType)],
			driverProps.driverName.data(), driverProps.driverInfo.data()
		);
		std::println(
			"[bench] run smoke={} warmup={} timed={} repeats={} extent={}x{} clock=not-read",
			_smoke ? 1 : 0, warmUp, timedFrames, repeats, benchWidth, benchHeight
		);

/**/

		auto& bindless = device()->bindless();
		const auto bounds = bindless.bounds();
		const std::array<u32, bindingCount> boundCounts {
			bounds.texture2D, bounds.texture2DArray, bounds.textureCube, bounds.texture3D, bounds.samplers
		};
		const auto vkDev = device()->vkDevice();

		/* Decided before any GPU work: what the set bounds and the plain limits allow. */
		Vector<u32> configs {};
		for (const auto config : { 1024uL, 16384uL, 65536uL }) {
			if (config <= boundCounts[0]) {
				configs.push_back(config);

			} else {
				std::println("[bench] config={} not run: above bindless bound {}", config, boundCounts[0]);
			}
		}

		const u64 images2d = static_cast<u64>(boundCounts[0]) + boundCounts[1] + boundCounts[2] + boundCounts[3];
		const u64 samplerCount = boundCounts[std::to_underlying(BindlessClass::eSampler)];
		size_t sides = 2uz;
		const auto plainLimit = [&](const StringView name_, const u64 needed_, const u32 limit_) {
			if (needed_ > limit_) {
				std::println("[bench] arenaSet not run: plain limit {} = {}", name_, limit_);
				sides = 1uz;
			}
		};
		plainLimit("maxPerStageDescriptorSampledImages", images2d, props.limits.maxPerStageDescriptorSampledImages);
		plainLimit("maxDescriptorSetSampledImages", images2d, props.limits.maxDescriptorSetSampledImages);
		/* Samplers do not count as stage resources; the colour attachment does. */
		plainLimit("maxPerStageResources", images2d + 1uLL, props.limits.maxPerStageResources);
		plainLimit("maxPerStageDescriptorSamplers", samplerCount, props.limits.maxPerStageDescriptorSamplers);
		plainLimit("maxDescriptorSetSamplers", samplerCount, props.limits.maxDescriptorSetSamplers);

/**/

		driver::vk::VkTimeline timeline { vkDev };
		vk::DescriptorSetLayout copyLayout {};
		vk::DescriptorPool copyPool {};
		std::array<vk::ShaderModule, 2> modules {};
		std::array<vk::PipelineLayout, 2> layouts {};
		std::array<vk::Pipeline, 2> pipelines {};
		Teardown guard {
			[&] {
				timeline.shutdown();
				for (auto o = 0uz; o < 2uz; ++o) {
					vkDev.destroyPipeline(pipelines[o]);
					vkDev.destroyPipelineLayout(layouts[o]);
					vkDev.destroyShaderModule(modules[o]);
				}
				vkDev.destroyDescriptorPool(copyPool);
				vkDev.destroyDescriptorSetLayout(copyLayout);
			}
		};

		/* The arena copies: same bindings and bounds, no update-after-bind; partially bound because only N slots are written. */
		std::array<vk::DescriptorSetLayoutBinding, bindingCount> bindings {};
		std::array<vk::DescriptorBindingFlags, bindingCount> bindingFlags {};
		std::array<vk::DescriptorPoolSize, bindingCount> poolSizes {};
		for (auto i = 0uL; i < bindingCount; ++i) {
			const auto type = i == std::to_underlying(BindlessClass::eSampler) ?
				vk::DescriptorType::eSampler :
				vk::DescriptorType::eSampledImage;
			bindings[i] = vk::DescriptorSetLayoutBinding { i, type, boundCounts[i], vk::ShaderStageFlagBits::eAll };
			bindingFlags[i] = vk::DescriptorBindingFlagBits::ePartiallyBound;
			poolSizes[i] = vk::DescriptorPoolSize { type, boundCounts[i] * copyCount };
		}
		const vk::DescriptorSetLayoutBindingFlagsCreateInfo flagsInfo { bindingCount, bindingFlags.data() };
		Vector<vk::DescriptorSet> copies {};
		if (sides == 2uz) {
			copyLayout = vkDev.createDescriptorSetLayout(
				vk::DescriptorSetLayoutCreateInfo { {}, bindingCount, bindings.data(), &flagsInfo }
			);
			copyPool = vkDev.createDescriptorPool(
				vk::DescriptorPoolCreateInfo { {}, copyCount, bindingCount, poolSizes.data() }
			);
			const std::array<vk::DescriptorSetLayout, copyCount> copyLayouts { copyLayout, copyLayout };
			for (const auto copy : vkDev.allocateDescriptorSets(
				vk::DescriptorSetAllocateInfo { copyPool, copyCount, copyLayouts.data() }
			)) {
				copies.push_back(copy);
			}
		}

/**/

		/* Both options run the same SPIR-V: the engine's own compile, captured, then rebuilt under two pipeline layouts. */
		auto vertex = parseStage("bindless-bench.vs", coverSource, lang::ir::EntryKind::eVertex);
		auto fragment = parseStage("bindless-bench.fs", sampleSource, lang::ir::EntryKind::eFragment);
		ASSERT_NE(vertex.intermediate, nullptr) << vertex.diagnostics;
		ASSERT_NE(fragment.intermediate, nullptr) << fragment.diagnostics;

		auto vertexStage = make_smr<Stage>(StageFlagBits::eVertex);
		auto fragmentStage = make_smr<Stage>(StageFlagBits::eFragment);
		vertexStage->setIntermediate(std::move(vertex.intermediate));
		fragmentStage->setIntermediate(std::move(fragment.intermediate));

		Guid guid;
		GuidGenerate(guid);
		auto effect = make_smr<AccelerationEffect>(
			std::move(guid),
			"bindless-bench",
			Vector<smr<Stage>> { std::move(vertexStage), std::move(fragmentStage) }
		);

		FixedState fixedState {};
		fixedState.colorFormats = { TextureFormat::eR32G32B32A32Sfloat };
		PipelineArtifact artifact {};
		VkPipelineBackend backend {};
		const auto engineCompile = backend.create(
			BackendRequest { .effect = std::move(effect), .state = fixedState, .kind = PipelineKind::eGraphics, .capture = &artifact }
		);
		ASSERT_NE(engineCompile, nullptr);
		ASSERT_EQ(artifact.stages.size(), 2uz);

		std::array<vk::PipelineShaderStageCreateInfo, 2> stages {};
		for (auto i = 0uz; i < 2uz; ++i) {
			modules[i] = vkDev.createShaderModule(
				vk::ShaderModuleCreateInfo { {}, artifact.stages[i].size() * sizeof(u32), artifact.stages[i].data() }
			);
			const auto stage = artifact.flags[i] == StageFlagBits::eVertex ?
				vk::ShaderStageFlagBits::eVertex :
				vk::ShaderStageFlagBits::eFragment;
			stages[i] = vk::PipelineShaderStageCreateInfo { {}, stage, modules[i], "main" };
		}

		const std::array<vk::DescriptorSetLayout, 2> setLayouts { vk::DescriptorSetLayout { bindless.layout() }, copyLayout };
		const vk::PushConstantRange pushRange { vk::ShaderStageFlagBits::eAll, 0uL, 64uL };
		const vk::PipelineVertexInputStateCreateInfo vertexInput {};
		const vk::PipelineInputAssemblyStateCreateInfo assembly { {}, vk::PrimitiveTopology::eTriangleList };
		const vk::PipelineViewportStateCreateInfo viewportState { {}, 1u, nullptr, 1u, nullptr };
		vk::PipelineRasterizationStateCreateInfo raster {};
		raster.lineWidth = 1.F;
		const vk::PipelineMultisampleStateCreateInfo multisample {};
		vk::PipelineColorBlendAttachmentState blendAttachment {};
		blendAttachment.colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
			vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA;
		const vk::PipelineColorBlendStateCreateInfo blend { {}, false, vk::LogicOp::eCopy, 1u, &blendAttachment };
		const std::array dynamics { vk::DynamicState::eViewport, vk::DynamicState::eScissor };
		const vk::PipelineDynamicStateCreateInfo dynamic { {}, static_cast<u32>(dynamics.size()), dynamics.data() };
		const auto colourFormat = vk::Format::eR32G32B32A32Sfloat;
		const vk::PipelineRenderingCreateInfo rendering { 0u, 1u, &colourFormat };

		for (auto o = 0uz; o < sides; ++o) {
			layouts[o] = vkDev.createPipelineLayout(vk::PipelineLayoutCreateInfo { {}, 1u, &setLayouts[o], 1u, &pushRange });
			vk::GraphicsPipelineCreateInfo info {
				{}, 2u, stages.data(), &vertexInput, &assembly, nullptr, &viewportState, &raster, &multisample, nullptr, &blend,
				&dynamic, layouts[o]
			};
			info.pNext = &rendering;
			pipelines[o] = vkDev.createGraphicsPipeline(nullptr, info).value;
		}

/**/

		Deque<FlatImage> images {};
		for (ref<const std::array<f32, 4>> colour : colours) {
			images.emplace_back(device(), colour, vk::Format::eR32G32B32A32Sfloat);
		}

		/* Registrations go to the device set at once; each arena copy replays them when its slot is idle. */
		Vector<Registration> log {};
		std::array<size_t, copyCount> cursor {};
		Vector<u32> textureSlots {};
		u32 samplerSlot = 0uL;
		u64 uabWrites = 0uLL;

		const auto registerSampler = [&] {
			const auto sampler = device()->sampler(SamplerDesc {});
			samplerSlot = bindless.add(sampler);
			++uabWrites; // counted per add (1 write each)
			log.push_back({ std::to_underlying(BindlessClass::eSampler), samplerSlot, VK_NULL_HANDLE, sampler });
		};

		const auto registerTextures = [&](const u32 total_) {
			while (textureSlots.size() < total_) {
				const auto view = std::bit_cast<VkImageView>(images[textureSlots.size() % 4uz].view());
				const auto slot = bindless.add(BindlessClass::eTexture2D, view);
				++uabWrites; // counted per add (1 write each)
				textureSlots.push_back(slot);
				log.push_back({ std::to_underlying(BindlessClass::eTexture2D), slot, view, VK_NULL_HANDLE });
			}
		};

		const auto replay = [&](const u32 copy_) {
			u64 writes = 0uLL;
			for (auto& at = cursor[copy_]; at < log.size(); ++at) {
				ref<const Registration> entry = log[at];
				const vk::DescriptorImageInfo imageInfo {
					entry.sampler, entry.view, entry.view ? vk::ImageLayout::eShaderReadOnlyOptimal : vk::ImageLayout::eUndefined
				};
				const auto type = entry.view ? vk::DescriptorType::eSampledImage : vk::DescriptorType::eSampler;
				vkDev.updateDescriptorSets(
					vk::WriteDescriptorSet { copies[copy_], entry.binding, entry.element, 1u, type, &imageInfo },
					{}
				);
				++writes;
			}

			return writes;
		};

/**/

		Declaration decl {};
		BlockBuilder builder { decl };
		const auto colour = builder.resource(
			"colour",
			ImageDesc {
				.format = vk::Format::eR32G32B32A32Sfloat,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { benchWidth, benchHeight, 1 }, .scale = 1.F },
				.layers = 1,
				.mips = 1,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = None
			},
			Lifetime::eTransient,
			Unwritten::eClear
		);

		const auto out = builder.import(
			"out",
			BufferDesc {
				.size = SizeRule {
					.mode = SizeRule::Mode::eFixed, .bytes = benchBytes, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
				}
			},
			RestingState { vk::ImageLayout::eUndefined, Access::eHostRead }
		);

		builder.pass<NoBody>("draw").kind(PassKind::eGraphics).writes(colour, Access::eColorWrite);
		builder.pass<NoBody>("copy").kind(PassKind::eTransfer).reads(colour, Access::eTransferSrc).writes(out, Access::eTransferDst);

		auto compiled = compile(std::move(decl));

		HostBuffer readback { device(), benchBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		TimestampPool timestamps { device(), 2uL };
		DeviceBlockSource source { device() };
		ResourcePool pool { source };
		constexpr TargetExtent extent { math::uivec3 { benchWidth, benchHeight, 1 } };
		FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, extent };
		state.activate();

/**/

		/* What the recorded frame uses. */
		size_t option = 0uz;
		u32 frameSlot = 0uL;
		bool copyOut = false;
		std::array<u32, 5> push {};

		LambdaBody drawBody {
			[&](ref<PassContext> c_) {
				c_.commands().resetTimestamps(timestamps, 0uL, 2uL);
				c_.commands().writeTimestamp(timestamps, 0uL, vk::PipelineStageFlagBits2::eTopOfPipe);
				const auto colors = std::array {
					engine::render::cmd::RenderingAttachment {
						whole(colour),
						vk::ImageLayout::eColorAttachmentOptimal,
						vk::AttachmentLoadOp::eClear,
						vk::AttachmentStoreOp::eStore,
						vk::ClearValue { vk::ClearColorValue { std::array { 0.F, 0.F, 0.F, 0.F } } }
					}
				};
				c_.beginRendering(
					engine::render::cmd::RenderingInfo { .colors = colors, .area = vk::Rect2D { { 0, 0 }, { benchWidth, benchHeight } } }
				);
				c_.commands().lambda(
					[&](ref<AccelCommandBuffer> cmd_) {
						const auto cmd = cmd_.vkCommandBuffer();
						const auto set = option == 0uz ? vk::DescriptorSet { bindless.set() } : copies[frameSlot];
						cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, pipelines[option]);
						cmd.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, layouts[option], 0u, set, {});
						cmd.pushConstants(
							layouts[option], vk::ShaderStageFlagBits::eAll, 0u, static_cast<u32>(sizeof(push)), push.data()
						);
						cmd.setViewport(
							0u,
							vk::Viewport { 0.F, 0.F, static_cast<float>(benchWidth), static_cast<float>(benchHeight), 0.F, 1.F }
						);
						cmd.setScissor(0u, vk::Rect2D { { 0, 0 }, { benchWidth, benchHeight } });
						cmd.draw(3u, 1u, 0u, 0u);
					}
				);
				c_.commands().endRendering();
				c_.commands().writeTimestamp(timestamps, 1uL, vk::PipelineStageFlagBits2::eBottomOfPipe);
			}
		};

		LambdaBody copyBody {
			[&](ref<PassContext> c_) {
				if (copyOut) {
					c_.commands().copy(whole(colour), out, benchWidth, benchHeight, 1uL);
				}
			}
		};

		const auto all = std::array<ptr<PassBody>, 2> { &drawBody, &copyBody };
		const std::array<ptr<PassBody>, 2> bodies { all[compiled->passes()[0].index], all[compiled->passes()[1].index] };
		const Executor::ResolveFn resolve = [&](const ResourceHandle handle_) -> Opt<DeviceResource> {
			if (handle_ != out) {
				return {};
			}
			return DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { readback.buffer.buffer }, .size = benchBytes };
		};

		CommandPools pools { device() };
		Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
		u64 frame = 0uLL;
		u64 arenaWrites = 0uLL;

		/* One submitted and awaited frame; returns the raster time in ms. */
		const auto renderFrame = [&] {
			frameSlot = static_cast<u32>(frame % copyCount);
			if (option == 1uz) {
				arenaWrites = replay(frameSlot);
			}
			u64 value = 0uLL;
			awaitOnFiber(
				[&] {
					value = executor.execute(*compiled, state, frameSlot, {}, bodies, timeline, frame, {}, resolve);
				}
			);
			awaitOnFiber(
				[&] {
					timeline.waitable(value)->wait();
					executor.retire(frameSlot, timeline);
				}
			);

			++frame;
			const auto ticks = timestamps.read();

			return timestampIntervalNs(ticks[0], ticks[1], timestamps.validBits(), timestamps.period()) * 1.e-6;
		};

		const auto exactFrame = [&] {
			copyOut = true;
			(void) renderFrame();
			copyOut = false;
			const auto words = readback.words();
			for (auto y = 0uz; y < benchHeight; ++y) {
				for (auto x = 0uz; x < benchWidth; ++x) {
					ref<const std::array<f32, 4>> expected = colours[(x ^ y) & 3uz];
					for (auto c = 0uz; c < 4uz; ++c) {
						const auto got = std::bit_cast<f32>(words[(y * benchWidth + x) * 4uz + c]);
						if (got != expected[c]) {
							ADD_FAILURE() << optionNames[option] << " pixel " << x << "," << y << " channel " << c << ": " << got;
							return false;
						}
					}
				}
			}

			return true;
		};

/**/

		/* Ascending, on one device set: each configuration adds to the one before, so none exceeds the 2D bound. */
		for (const auto config : configs) {
			/* One write count per frame: first after the bulk registration, then with the N-th added, then steady. */
			constexpr std::array frameKinds { "first", "second", "steady", "registration", "following", "steadyAfter" };
			std::array<std::array<u64, frameKinds.size()>, 2> writes {};
			for (auto k = 0uz; k < frameKinds.size(); ++k) {
				const auto before = uabWrites;
				if (k == 0uz) {
					if (log.empty()) {
						registerSampler();
					}
					registerTextures(config - 1uL);

				} else if (k == 3uz) {
					registerTextures(config);
				}

				writes[0][k] = uabWrites - before;
				option = sides - 1uz;
				for (auto i = 0uL; i < 4uL; ++i) {
					push[i] = textureSlots[i * (config / 4uL) + i];
				}
				push[4] = samplerSlot;
				(void) renderFrame();
				writes[1][k] = arenaWrites;
			}

			for (auto o = 0uz; o < sides; ++o) {
				std::print("[bench] writes config={} option={}", config, optionNames[o]);
				for (auto k = 0uz; k < frameKinds.size(); ++k) {
					std::print(" {}={}", frameKinds[k], writes[o][k]);
				}
				std::println("");
			}

			std::array<RepeatStats, 2> stats {};
			for (auto r = 0uL; r < repeats; ++r) {
				for (option = 0uz; option < sides; ++option) {
					for (auto i = 0uL; i < warmUp; ++i) {
						(void) renderFrame();
					}
					Vector<double> samples {};
					samples.reserve(timedFrames);
					for (auto i = 0uL; i < timedFrames; ++i) {
						samples.push_back(renderFrame());
					}
					stats[option].medians.push_back(quantile(samples, .5));
					stats[option].worstP95 = std::max(stats[option].worstP95, quantile(samples, .95));
				}
			}
			for (option = 0uz; option < sides; ++option) {
				stats[option].exact = exactFrame();
			}

			u32 wins = 0uL;
			double minMargin = std::numeric_limits<double>::max();
			for (auto r = 0uz; sides == 2uz && r < repeats; ++r) {
				const auto margin = stats[0].medians[r] - stats[1].medians[r];
				wins += margin > 0. ? 1uL : 0uL;
				minMargin = std::min(minMargin, margin);
			}
			const auto faster = sides == 2uz && wins == repeats && minMargin > std::max(spreadOf(stats[0].medians), spreadOf(stats[1].medians));

			for (auto o = 0uz; o < sides; ++o) {
				String medians {};
				for (const auto value : stats[o].medians) {
					medians += std::format("{}{:.6f}", medians.empty() ? "" : ",", value);
				}
				std::println(
					"[bench] timing config={} option={} repeats={} median_ms={:.6f} spread_ms={:.6f} wins={} min_margin_ms={} faster={} "
					"worst_p95_ms={:.6f} exact={} medians_ms={}",
					config,
					optionNames[o],
					repeats,
					quantile(stats[o].medians, .5),
					spreadOf(stats[o].medians),
					o == 0uz ? String { "-" } : std::format("{}", wins),
					o == 0uz ? String { "-" } : std::format("{:.6f}", minMargin),
					o == 1uz && faster ? "arenaSet" : "-",
					stats[o].worstP95,
					stats[o].exact ? "yes" : "no",
					medians
				);
			}
		}

/**/

		/* Pool bytes are calculated, bound x descriptor size; the extension is read only, never enabled. */
		const auto extensions = device()->vkPhysicalDevice().enumerateDeviceExtensionProperties();
		const auto listed = std::ranges::any_of(
			extensions,
			[](ref<const vk::ExtensionProperties> extension_) {
				return StringView { extension_.extensionName.data() } == VK_EXT_DESCRIPTOR_BUFFER_EXTENSION_NAME;
			}
		);
		if (not listed) {
			std::println("[bench] pool not measured: no descriptor size source");

		} else {
			const auto sizeChain = device()->vkPhysicalDevice().getProperties2<
				vk::PhysicalDeviceProperties2, vk::PhysicalDeviceDescriptorBufferPropertiesEXT>();
			const auto& sizes = sizeChain.get<vk::PhysicalDeviceDescriptorBufferPropertiesEXT>();
			std::println(
				"[bench] descriptor sampledImage={} sampler={} source=VkPhysicalDeviceDescriptorBufferPropertiesEXT",
				sizes.sampledImageDescriptorSize, sizes.samplerDescriptorSize
			);
			const BindlessCapacity defaults {};
			const std::array<u32, bindingCount> defaultCounts {
				defaults.texture2D, defaults.texture2DArray, defaults.textureCube, defaults.texture3D, defaults.samplers
			};
			for (auto o = 0uz; o < sides; ++o) {
				const u64 sets = o == 0uz ? 1uLL : copyCount;
				u64 total = 0uLL;
				u64 defaultTotal = 0uLL;
				for (auto i = 0uL; i < bindingCount; ++i) {
					const u64 size = i == std::to_underlying(BindlessClass::eSampler) ?
						sizes.samplerDescriptorSize :
						sizes.sampledImageDescriptorSize;
					const auto bytes = sets * boundCounts[i] * size;
					total += bytes;
					defaultTotal += sets * defaultCounts[i] * size;
					std::println("[bench] pool option={} binding={} bound={} sets={} bytes={}", optionNames[o], i, boundCounts[i], sets, bytes);
				}
				std::println("[bench] pool option={} total_bytes={} default_bounds_bytes={} source=calc", optionNames[o], total, defaultTotal);
			}
		}

		guard.fire();
	}
}

/**/

namespace {
	[[nodiscard]] double quantile(Vector<double> samples_, const double q_) {
		std::ranges::sort(samples_);

		return samples_[std::min(samples_.size() - 1uz, static_cast<size_t>(q_ * static_cast<double>(samples_.size())))];
	}

	[[nodiscard]] double spreadOf(ref<const Vector<double>> values_) {
		const auto [low, high] = std::ranges::minmax(values_);

		return high - low;
	}
}
