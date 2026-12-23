#include "../pch.h"

/**/

#include <Engine.Common/Collection/Deque.hpp>
#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ComputeEffect.hpp"
#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/FlatImage.hpp"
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
	constexpr u32 frameSide = 32uL;
	constexpr u64 frameBytes = static_cast<u64>(frameSide) * frameSide * 16uLL;
	constexpr u32 third = 11uL;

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

	constexpr StringView legacySource = R"(
@input (mode = bind, id = "tint", class = uniform) block tint { f32vec4 value; };
@input (mode = bind, id = "block", class = push) block legacy { u32 cascade; };
@output (mode = forward, id = "color") f32vec4 color;

fn main() {
	color = f32vec4(f32(legacy.cascade) / 4.0, tint.value.x, 0.0, 1.0);
}
)";

	constexpr StringView sizeSource =
		"@input (mode = bind, id = \"bindless.texture2d\", class = texture) texture2d[] textures;\n"
		"@input (mode = bind, id = \"bindless.sampler\", class = sampler) sampler[] samplers;\n"
		"@input (mode = bind, id = \"block\", class = push) block slots { u32[5] values; };\n"
		"@output (mode = bind, id = \"dst\", class = storage, access = write) block dst { u32[] values; };\n"
		"@compute (local_size = [64, 1, 1])\n"
		"fn main() {\n"
		"\tdst.values[0] = u32(texture_size(textures[slots.values[0u]], samplers[slots.values[4u]], 0).x);\n"
		"}\n";

	[[nodiscard]] math::fvec4 slotColour(const u32 k_);

	[[nodiscard]] smr<const AccelerationPipeline> makeGraphicsPipeline(const StringView fragment_);

	/** Four 1x1 textures and a sampler in the device set; `push` holds their slots, the sampler last. */
	struct SlotTextures {
	public:
		explicit SlotTextures(ref<const sptr<Device>> device_) :
			device(device_) {
			for (auto k = 0uL; k < 4uL; ++k) {
				const auto colour = slotColour(k);
				images.emplace_back(device_, std::array { colour.x, colour.y, colour.z, colour.w }, vk::Format::eR32G32B32A32Sfloat);
				push[k] = device->bindless().add(BindlessClass::eTexture2D, std::bit_cast<VkImageView>(images.back().view()));
			}
			push[4] = device->bindless().add(device->sampler(SamplerDesc {}));
		}

		~SlotTextures() {
			driver::vk::VkTimeline timeline { device->vkDevice() };
			for (auto k = 0uL; k < 4uL; ++k) {
				device->bindless().free(BindlessClass::eTexture2D, push[k], RetireTag { &timeline, 0uLL });
			}
			device->bindless().free(BindlessClass::eSampler, push[4], RetireTag { &timeline, 0uLL });

			(void) device->bindless().collect();
			timeline.shutdown();
		}

	public:
		sptr<Device> device;
		Deque<FlatImage> images;
		std::array<u32, 5> push {};
	};

	void draw(
		ref<PassContext> context_,
		ref<const ResourceHandle> colour_,
		const u32 left_,
		const u32 width_,
		const vk::AttachmentLoadOp load_
	);

	[[nodiscard]] bool expectPixel(ref<HostBuffer> out_, const u32 x_, const u32 y_, ref<const math::fvec4> expected_);

	void expectFilled(ref<HostBuffer> out_, ref<const math::fvec4> expected_);

	[[nodiscard]] std::function<void(ref<PassContext>, ResourceHandle)> sampling(
		smr<const AccelerationPipeline> pipeline_,
		ref<const std::array<u32, 5>> push_
	);
}

namespace hg::test::gpu {
	class BindlessSet :
		public ExecutorGpu {
	protected:
		/** When set, `renderFrame` imports it as a storage target of the draw pass, under `_dstHandle`. */
		ptr<HostBuffer> _dst = nullptr;
		ResourceHandle _dstHandle {};

	protected:
		/**
		 * One frame: an imported bindless set read by one raster pass, its 32x32 target copied to `out_`; returns the frame's timeline value.
		 * `inFlight_` runs after the submit and before the frame is awaited.
		 */
		u64 renderFrame(
			ref<driver::vk::VkTimeline> timeline_,
			ref<HostBuffer> out_,
			ref<const std::function<void(ref<PassContext>, ResourceHandle)>> draw_,
			ref<const FrameSync> sync_ = noSync,
			ref<const std::function<void(u64)>> inFlight_ = {}
		) {
			const ImageDesc colourDesc {
				.format = vk::Format::eR32G32B32A32Sfloat,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { frameSide, frameSide, 1 }, .scale = 1.F },
				.layers = 1,
				.mips = 1,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = None
			};

			Declaration decl {};
			BlockBuilder builder { decl };
			const auto set = builder.import(
				"bindless",
				SetDesc { .name = "bindless", .elements = ResourceKind::eImage },
				RestingState { vk::ImageLayout::eUndefined, Access::eSampled }
			);
			const auto colour = builder.resource("colour", colourDesc, Lifetime::eTransient, Unwritten::eClear);
			const auto out = builder.import(
				"out",
				BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = frameBytes } },
				RestingState { vk::ImageLayout::eUndefined, Access::eHostRead }
			);

			auto drawPass = builder.pass<NoBody>("draw");
			drawPass.kind(PassKind::eGraphics).reads(set, Access::eSampled).writes(colour, Access::eColorWrite);
			if (_dst != nullptr) {
				_dstHandle = builder.import(
					"dst",
					BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = frameBytes } },
					RestingState { vk::ImageLayout::eUndefined, Access::eHostRead }
				);
				drawPass.writes(_dstHandle, Access::eStorageWrite);
			}

			builder.pass<NoBody>("copy").kind(PassKind::eTransfer).reads(colour, Access::eTransferSrc).writes(out, Access::eTransferDst);

			auto compiled = compile(std::move(decl));

			DeviceBlockSource source { device() };
			ResourcePool pool { source };
			constexpr TargetExtent extent { math::uivec3 { frameSide, frameSide, 1 } };
			FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, extent };
			state.activate();

			LambdaBody drawBody { [&](ref<PassContext> c_) { draw_(c_, colour); } };
			LambdaBody copyBody {
				[&](ref<PassContext> c_) {
					c_.commands().copy(whole(colour), out, frameSide, frameSide, 1uL);
				}
			};
			const auto all = std::array<ptr<PassBody>, 2> { &drawBody, &copyBody };
			const std::array<ptr<PassBody>, 2> bodies { all[compiled->passes()[0].index], all[compiled->passes()[1].index] };

			const Executor::ResolveFn resolve = [&](const ResourceHandle handle_) -> Opt<DeviceResource> {
				if (_dst != nullptr && handle_ == _dstHandle) {
					return DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { _dst->buffer.buffer }, .size = frameBytes };
				}

				if (handle_ != out) {
					return {};
				}

				return DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { out_.buffer.buffer }, .size = frameBytes };
			};

			CommandPools pools { device() };
			Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
			u64 value = 0uLL;
			awaitOnFiber(
				[&] {
					value = executor.execute(*compiled, state, 0uL, {}, bodies, timeline_, 0uLL, {}, resolve, {}, {}, {}, {}, sync_);
				}
			);

			if (inFlight_) {
				inFlight_(value);
			}

			awaitOnFiber(
				[&] {
					timeline_.waitable(value)->wait();
					executor.retire(0uL, timeline_);
				}
			);

			return value;
		}
	};

	TEST_F(BindlessSet, CreatedAtSetupWithClampedBounds) {
		const auto props = device()->vkPhysicalDevice().getProperties2<
			vk::PhysicalDeviceProperties2, vk::PhysicalDeviceVulkan12Properties>();
		const auto expected = clampBindless(BindlessCapacity {}, props.get<vk::PhysicalDeviceVulkan12Properties>());
		ASSERT_TRUE(expected.has_value());
		EXPECT_EQ(device()->bindless().bounds(), expected.value());
		EXPECT_NE(device()->bindless().set(), nullptr);
	}

	TEST_F(BindlessSet, AddUsesFifoAfterCollect) {
		auto first = FlatImage { device(), { 1.F, 0.F, 0.F, 1.F } };
		const auto view = std::bit_cast<VkImageView>(first.view());
		auto timeline = driver::vk::VkTimeline { device()->vkDevice() };

		{
			auto set = engine::graphics::BindlessSet { *device(), BindlessCapacity { 4uL, 4uL, 4uL, 4uL, 4uL } };
			EXPECT_EQ(set.add(BindlessClass::eTexture2D, view), 0uL);
			EXPECT_EQ(set.add(BindlessClass::eTexture2D, view), 1uL);

			// destroyed by collect; validation reports it as leaked otherwise
			const auto owned = static_cast<VkImageView>(device()->vkDevice().createImageView(
				vk::ImageViewCreateInfo {
					{}, first.resource.image, vk::ImageViewType::e2D, vk::Format::eR16G16B16A16Sfloat, {},
					vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL }
				}
			));
			EXPECT_EQ(set.add(BindlessClass::eTexture2D, owned), 2uL);

			set.free(BindlessClass::eTexture2D, 1uL, RetireTag { &timeline, 0uLL });
			set.free(BindlessClass::eTexture2D, 2uL, RetireTag { &timeline, 0uLL }, owned);
			EXPECT_EQ(set.add(BindlessClass::eTexture2D, view), 3uL);
			EXPECT_EQ(set.collect(), 2uL);
			EXPECT_EQ(set.add(BindlessClass::eTexture2D, view), 1uL);
			EXPECT_EQ(set.add(BindlessClass::eTexture2D, view), 2uL);

			set.free(BindlessClass::eTexture2D, 0uL, RetireTag { &timeline, 1uLL });
			EXPECT_EQ(set.collect(), 0uL);
			// slot 0 is still pending
			EXPECT_DEATH(set.free(BindlessClass::eTexture2D, 0uL, RetireTag { &timeline, 1uLL }), "slot 0 is still pending");

			for (const auto slot : { 1uL, 2uL, 3uL }) {
				set.free(BindlessClass::eTexture2D, slot, RetireTag { &timeline, 0uLL });
			}
			EXPECT_EQ(set.collect(), 3uL);
			// slot 1 is already recycled
			EXPECT_DEATH(set.free(BindlessClass::eTexture2D, 1uL, RetireTag { &timeline, 0uLL }), "slot 1 is already recycled");

			auto single = engine::graphics::BindlessSet { *device(), BindlessCapacity { 1uL, 1uL, 1uL, 1uL, 1uL } };
			EXPECT_EQ(single.add(BindlessClass::eTexture2D, view), 0uL);
			EXPECT_DEATH(single.add(BindlessClass::eTexture2D, view), "Texture2D is full");
			// the other texture classes alone exceed any limit, so no 2D slot is left
			EXPECT_DEATH(
				(engine::graphics::BindlessSet { *device(), BindlessCapacity { 1uL, ~0u, ~0u, ~0u, 1uL } }),
				"leaves no bindless slot for 2D textures"
			);

			device()->vkDevice().waitIdle();
		}
	}

	TEST_F(BindlessSet, GraphPassSamplesByNonUniformIndex) {
		SlotTextures textures { device() };
		const auto pipeline = makeGraphicsPipeline(sampleSource);
		ASSERT_NE(pipeline, nullptr);
		HostBuffer out { device(), frameBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		driver::vk::VkTimeline timeline { device()->vkDevice() };

		(void) renderFrame(
			timeline,
			out,
			[&](ref<PassContext> c_, const ResourceHandle colour_) {
				c_.commands().bindGraphicsPipeline(clone(pipeline).into<GraphicsPipeline>());
				c_.commands().pushConstants(0uL, std::as_bytes(std::span { textures.push }));
				draw(c_, colour_, 0uL, frameSide, vk::AttachmentLoadOp::eClear);
			}
		);
		timeline.shutdown();

		for (auto y = 0uL; y < frameSide; ++y) {
			for (auto x = 0uL; x < frameSide; ++x) {
				if (not expectPixel(out, x, y, slotColour((x ^ y) & 3uL))) {
					return;
				}
			}
		}

		expectNoMessages(validation().messages());
	}

	// A legacy layout (own set 0, u32 cascade push, as the shadow pass) disturbs set 0; the next bindless draw rebinds it.
	TEST_F(BindlessSet, RebindsAfterLegacyLayout) {
		SlotTextures textures { device() };
		const auto pipeline = makeGraphicsPipeline(sampleSource);
		const auto legacy = makeGraphicsPipeline(legacySource);
		ASSERT_NE(pipeline, nullptr);
		ASSERT_NE(legacy, nullptr);
		HostBuffer out { device(), frameBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		driver::vk::VkTimeline timeline { device()->vkDevice() };
		const math::fvec4 tint { 0.5F, 0.F, 0.F, 0.F };
		const u32 cascade = 2uL;

		(void) renderFrame(
			timeline,
			out,
			[&](ref<PassContext> c_, const ResourceHandle colour_) {
				const auto drawBindless = [&](const u32 left_, const u32 width_, const vk::AttachmentLoadOp load_) {
					c_.commands().bindGraphicsPipeline(clone(pipeline).into<GraphicsPipeline>());
					c_.commands().pushConstants(0uL, std::as_bytes(std::span { textures.push }));
					draw(c_, colour_, left_, width_, load_);
				};

				drawBindless(0uL, third, vk::AttachmentLoadOp::eClear);

				c_.commands().bindGraphicsPipeline(clone(legacy).into<GraphicsPipeline>());
				c_.commands().bindData(StringView { "tint" }, std::as_bytes(std::span { &tint, 1uz }));
				c_.commands().pushConstants(0uL, std::as_bytes(std::span { &cascade, 1uz }));
				draw(c_, colour_, third, third, vk::AttachmentLoadOp::eLoad);

				drawBindless(2uL * third, frameSide - 2uL * third, vk::AttachmentLoadOp::eLoad);
			}
		);
		timeline.shutdown();

		for (auto y = 0uL; y < frameSide; ++y) {
			for (auto x = 0uL; x < frameSide; ++x) {
				const auto middle = x >= third && x < 2uL * third;
				if (not expectPixel(out, x, y, middle ? math::fvec4 { 0.5F, 0.5F, 0.F, 1.F } : slotColour((x ^ y) & 3uL))) {
					return;
				}
			}
		}

		expectNoMessages(validation().messages());
	}

	// A compute and a graphics bindless pipeline in one record each need set 0 at their own bind point.
	TEST_F(BindlessSet, RebindsPerBindPoint) {
		SlotTextures textures { device() };
		const auto pipeline = makeGraphicsPipeline(sampleSource);
		ASSERT_NE(pipeline, nullptr);
		VkPipelineBackend backend {};
		const FixedState state {};
		const auto compute = backend.create(
			BackendRequest { .effect = makeComputeEffect("bindless-size", sizeSource), .state = state, .kind = PipelineKind::eCompute }
		);
		ASSERT_NE(compute, nullptr);
		HostBuffer out { device(), frameBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		driver::vk::VkTimeline timeline { device()->vkDevice() };
		HostBuffer dst { device(), frameBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
		dst.words()[0] = 0uL;
		_dst = &dst;

		(void) renderFrame(
			timeline,
			out,
			[&](ref<PassContext> c_, const ResourceHandle colour_) {
				c_.commands().bindComputePipeline(clone(compute).into<ComputePipeline>());
				c_.commands().bindBuffer(StringView { "dst" }, _dstHandle, 0uLL, frameBytes);
				c_.commands().pushConstants(0uL, std::as_bytes(std::span { textures.push }));
				c_.commands().dispatch(1uL, 1uL, 1uL);

				c_.commands().bindGraphicsPipeline(clone(pipeline).into<GraphicsPipeline>());
				c_.commands().pushConstants(0uL, std::as_bytes(std::span { textures.push }));
				draw(c_, colour_, 0uL, frameSide, vk::AttachmentLoadOp::eClear);

				// The graph barriers of a graphics pass do not cover its dispatch; recorded last, a lambda cannot mask the rebind.
				c_.commands().lambda(
					[](ref<AccelCommandBuffer> cmd_) {
						const vk::MemoryBarrier2 barrier {
							vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageWrite,
							vk::PipelineStageFlagBits2::eHost, vk::AccessFlagBits2::eHostRead
						};
						cmd_.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, barrier });
					}
				);
			}
		);
		timeline.shutdown();

		EXPECT_EQ(dst.words()[0], 1uL);

		for (auto y = 0uL; y < frameSide; ++y) {
			for (auto x = 0uL; x < frameSide; ++x) {
				if (not expectPixel(out, x, y, slotColour((x ^ y) & 3uL))) {
					return;
				}
			}
		}

		expectNoMessages(validation().messages());
	}

	// A lambda binds its own set 0; the next draw, with no state change in between, rebinds the bindless set.
	TEST_F(BindlessSet, RebindsAfterLambda) {
		SlotTextures textures { device() };
		const auto pipeline = makeGraphicsPipeline(sampleSource);
		ASSERT_NE(pipeline, nullptr);
		HostBuffer out { device(), frameBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		driver::vk::VkTimeline timeline { device()->vkDevice() };

		const auto vkDevice = static_cast<VkDevice>(device()->vkDevice());
		const VkDescriptorSetLayoutBinding binding { 0uL, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1uL, VK_SHADER_STAGE_ALL, nullptr };
		const VkDescriptorSetLayoutCreateInfo setInfo { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0uL, 1uL, &binding };
		VkDescriptorSetLayout setLayout {};
		ASSERT_EQ(vkCreateDescriptorSetLayout(vkDevice, &setInfo, nullptr, &setLayout), VK_SUCCESS);

		const VkPipelineLayoutCreateInfo layoutInfo {
			VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0uL, 1uL, &setLayout, 0uL, nullptr
		};
		VkPipelineLayout layout {};
		ASSERT_EQ(vkCreatePipelineLayout(vkDevice, &layoutInfo, nullptr, &layout), VK_SUCCESS);

		const VkDescriptorPoolSize size { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1uL };
		const VkDescriptorPoolCreateInfo poolInfo { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0uL, 1uL, 1uL, &size };
		VkDescriptorPool pool {};
		ASSERT_EQ(vkCreateDescriptorPool(vkDevice, &poolInfo, nullptr, &pool), VK_SUCCESS);

		const VkDescriptorSetAllocateInfo allocateInfo { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, pool, 1uL, &setLayout };
		VkDescriptorSet foreign {};
		ASSERT_EQ(vkAllocateDescriptorSets(vkDevice, &allocateInfo, &foreign), VK_SUCCESS);

		(void) renderFrame(
			timeline,
			out,
			[&](ref<PassContext> c_, const ResourceHandle colour_) {
				c_.commands().bindGraphicsPipeline(clone(pipeline).into<GraphicsPipeline>());
				c_.commands().pushConstants(0uL, std::as_bytes(std::span { textures.push }));
				draw(c_, colour_, 0uL, third, vk::AttachmentLoadOp::eClear);

				c_.commands().lambda(
					[&](ref<AccelCommandBuffer> cmd_) {
						vkCmdBindDescriptorSets(
							static_cast<VkCommandBuffer>(cmd_.vkCommandBuffer()),
							VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0uL, 1uL, &foreign, 0uL, nullptr
						);
					}
				);

				draw(c_, colour_, third, frameSide - third, vk::AttachmentLoadOp::eLoad);
			}
		);
		timeline.shutdown();

		expectNoMessages(validation().messages());

		vkDestroyDescriptorPool(vkDevice, pool, nullptr);
		vkDestroyPipelineLayout(vkDevice, layout, nullptr);
		vkDestroyDescriptorSetLayout(vkDevice, setLayout, nullptr);

		for (auto y = 0uL; y < frameSide; ++y) {
			for (auto x = 0uL; x < frameSide; ++x) {
				if (not expectPixel(out, x, y, slotColour((x ^ y) & 3uL))) {
					return;
				}
			}
		}
	}

	// A renamed texture takes a new slot; the freed one stays untouched while the frame that reads it is held on the GPU.
	TEST_F(BindlessSet, RenameAcrossTwoFramesInFlight) {
		auto red = FlatImage { device(), { 1.F, 0.F, 0.F, 1.F } };
		auto green = FlatImage { device(), { 0.F, 1.F, 0.F, 1.F } };
		const auto pipeline = makeGraphicsPipeline(sampleSource);
		ASSERT_NE(pipeline, nullptr);
		auto& set = device()->bindless();
		const auto sampler = set.add(device()->sampler(SamplerDesc {}));
		const auto slot = set.add(BindlessClass::eTexture2D, std::bit_cast<VkImageView>(red.view()));
		u32 renamed = 0uL;
		HostBuffer outA { device(), frameBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		HostBuffer outB { device(), frameBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		driver::vk::VkTimeline timeline { device()->vkDevice() };

		{
			// eAllCommands, so the fragment reads are held too
			auto hold = HostGate { device(), validation() };
			const auto gated = FrameSync {
				.waits = { hold.semaphore }, .waitStages = { vk::PipelineStageFlagBits2::eAllCommands }, .signals = {}
			};

			(void) renderFrame(
				timeline,
				outA,
				sampling(pipeline, { slot, slot, slot, slot, sampler }),
				gated,
				[&](const u64 valueA_) {
					renamed = set.add(BindlessClass::eTexture2D, std::bit_cast<VkImageView>(green.view()));
					EXPECT_NE(renamed, slot);
					(void) renderFrame(
						timeline,
						outB,
						sampling(pipeline, { renamed, renamed, renamed, renamed, sampler }),
						noSync,
						[&](u64) {
							set.free(BindlessClass::eTexture2D, slot, RetireTag { &timeline, valueA_ });
							EXPECT_EQ(set.collect(), 0uL);
							hold.release();
						}
					);
				}
			);
		}

		set.free(BindlessClass::eTexture2D, renamed, RetireTag { &timeline, 0uLL });
		set.free(BindlessClass::eSampler, sampler, RetireTag { &timeline, 0uLL });
		EXPECT_EQ(set.collect(), 3uL);
		timeline.shutdown();

		expectFilled(outA, { 1.F, 0.F, 0.F, 1.F });
		expectFilled(outB, { 0.F, 1.F, 0.F, 1.F });
		expectNoMessages(validation().messages());
	}

	TEST_F(BindlessSet, FreedSlotHoldsFallbackAfterTag) {
		auto blue = FlatImage { device(), { 0.F, 0.F, 1.F, 1.F } };
		const auto pipeline = makeGraphicsPipeline(sampleSource);
		ASSERT_NE(pipeline, nullptr);
		auto& set = device()->bindless();
		const auto sampler = set.add(device()->sampler(SamplerDesc {}));
		const auto slot = set.add(BindlessClass::eTexture2D, std::bit_cast<VkImageView>(blue.view()));
		const std::array<u32, 5> push { slot, slot, slot, slot, sampler };
		HostBuffer outA { device(), frameBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		HostBuffer outB { device(), frameBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		driver::vk::VkTimeline timeline { device()->vkDevice() };

		{
			auto hold = HostGate { device(), validation() };
			const auto gated = FrameSync {
				.waits = { hold.semaphore }, .waitStages = { vk::PipelineStageFlagBits2::eAllCommands }, .signals = {}
			};

			(void) renderFrame(
				timeline,
				outA,
				sampling(pipeline, push),
				gated,
				[&](const u64 valueA_) {
					set.free(BindlessClass::eTexture2D, slot, RetireTag { &timeline, valueA_ });
					EXPECT_EQ(set.collect(), 0uL);
					hold.release();
				}
			);
		}

		EXPECT_EQ(set.collect(), 1uL);
		// the stale index now reads the fallback
		(void) renderFrame(timeline, outB, sampling(pipeline, push));
		set.free(BindlessClass::eSampler, sampler, RetireTag { &timeline, 0uLL });
		EXPECT_EQ(set.collect(), 1uL);
		timeline.shutdown();

		expectFilled(outA, { 0.F, 0.F, 1.F, 1.F });
		expectFilled(outB, { 0.F, 0.F, 0.F, 0.F });
		expectNoMessages(validation().messages());
	}
}

/**/

namespace {
	[[nodiscard]] math::fvec4 slotColour(const u32 k_) {
		const auto f = static_cast<f32>(k_) / 4.F;
		return math::fvec4 { f, 1.F - f, 0.25F, 1.F };
	}

	[[nodiscard]] smr<const AccelerationPipeline> makeGraphicsPipeline(const StringView fragment_) {
		auto vertex = parseStage("bindless-cover.vs", coverSource, lang::ir::EntryKind::eVertex);
		auto fragment = parseStage("bindless.fs", fragment_, lang::ir::EntryKind::eFragment);
		if (vertex.intermediate == nullptr || fragment.intermediate == nullptr) {
			ADD_FAILURE() << vertex.diagnostics + fragment.diagnostics;
			return {};
		}

		auto vertexStage = make_smr<Stage>(StageFlagBits::eVertex);
		auto fragmentStage = make_smr<Stage>(StageFlagBits::eFragment);
		vertexStage->setIntermediate(std::move(vertex.intermediate));
		fragmentStage->setIntermediate(std::move(fragment.intermediate));

		Guid guid;
		GuidGenerate(guid);
		auto effect = make_smr<AccelerationEffect>(
			std::move(guid),
			"bindless-draw",
			Vector<smr<Stage>> { std::move(vertexStage), std::move(fragmentStage) }
		);

		FixedState state {};
		state.colorFormats = { TextureFormat::eR32G32B32A32Sfloat };
		VkPipelineBackend backend {};
		return backend.create(BackendRequest { .effect = std::move(effect), .state = state, .kind = PipelineKind::eGraphics });
	}

	void draw(
		ref<PassContext> context_,
		ref<const ResourceHandle> colour_,
		const u32 left_,
		const u32 width_,
		const vk::AttachmentLoadOp load_
	) {
		const auto colors = std::array {
			engine::render::cmd::RenderingAttachment {
				whole(colour_),
				vk::ImageLayout::eColorAttachmentOptimal,
				load_,
				vk::AttachmentStoreOp::eStore,
				vk::ClearValue { vk::ClearColorValue { std::array { 0.F, 0.F, 0.F, 0.F } } }
			}
		};
		context_.beginRendering(
			engine::render::cmd::RenderingInfo {
				.colors = colors,
				.area = vk::Rect2D { { static_cast<std::int32_t>(left_), 0L }, { width_, frameSide } }
			}
		);

		context_.commands().drawDispatch(1uL, 0uL, 3uL, 0uL);
		context_.commands().endRendering();
	}

	[[nodiscard]] bool expectPixel(ref<HostBuffer> out_, const u32 x_, const u32 y_, ref<const math::fvec4> expected_) {
		const auto words = out_.words();
		const auto base = (static_cast<size_t>(y_) * frameSide + x_) * 4uz;
		const std::array expected { expected_.x, expected_.y, expected_.z, expected_.w };

		for (auto c = 0uz; c < 4uz; ++c) {
			if (std::bit_cast<f32>(words[base + c]) != expected[c]) {
				ADD_FAILURE() << "pixel " << x_ << "," << y_ << " channel " << c << ": " << std::bit_cast<f32>(words[base + c])
					<< " != " << expected[c];
				return false;
			}
		}

		return true;
	}

	void expectFilled(ref<HostBuffer> out_, ref<const math::fvec4> expected_) {
		for (auto y = 0uL; y < frameSide; ++y) {
			for (auto x = 0uL; x < frameSide; ++x) {
				if (not expectPixel(out_, x, y, expected_)) {
					return;
				}
			}
		}
	}

	[[nodiscard]] std::function<void(ref<PassContext>, ResourceHandle)> sampling(
		smr<const AccelerationPipeline> pipeline_,
		ref<const std::array<u32, 5>> push_
	) {
		return [pipeline_ = std::move(pipeline_), push_](ref<PassContext> c_, const ResourceHandle colour_) {
			c_.commands().bindGraphicsPipeline(clone(pipeline_).into<GraphicsPipeline>());
			c_.commands().pushConstants(0uL, std::as_bytes(std::span { push_ }));
			draw(c_, colour_, 0uL, frameSide, vk::AttachmentLoadOp::eClear);
		};
	}
}
