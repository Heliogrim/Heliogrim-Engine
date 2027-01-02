#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/SceneGpu.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Render;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.Scene;
import Engine.Reflow;
import Engine.Scheduler;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::render::graph;
using namespace hg::engine::accel;

namespace hg::test::gpu {
	namespace {
		constexpr auto uiFormat = vk::Format::eB8G8R8A8Unorm;
		constexpr auto uiBytes = static_cast<u64>(sceneSide) * sceneSide * 4uLL;

		/** Copies the imported `target` into the imported buffer `uiReadback` after the ui passes wrote it. */
		class UiReadbackBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "ui-readback";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("uiReadback"));
				const auto target = builder_.import(
					"target",
					ImageDesc {
						.format = uiFormat,
						.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = {}, .scale = 1.F },
						.layers = 1uL,
						.mips = 1uL,
						.samples = vk::SampleCountFlagBits::e1,
						.clear = None,
						.cube = false
					},
					RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled }
				);
				const SizeRule fixed {
					.mode = SizeRule::Mode::eFixed, .bytes = uiBytes, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
				};
				const auto out = builder_.import(
					"uiReadback", BufferDesc { .size = fixed }, RestingState { vk::ImageLayout::eUndefined, Access::eTransferDst }
				);
				builder_.pass("uiReadback", [target, out] { return makeBody<ImageCopyBody>(target, out, sceneSide, sceneSide); })
				        .kind(PassKind::eTransfer)
				        .reads(target, Access::eTransferSrc)
				        .writes(out, Access::eTransferDst);
				builder_.slot(slot("present")).contributes(out);
			}
		};

		/** Two full-target quads in one host buffer: vertices 0-3 `under`, 4-7 `over`; indices 0-5 and 6-11 (rebased by 4). */
		struct UiQuads {
			UiQuads(ref<const sptr<graphics::Device>> device_, const math::vec4_t<u8> under_, const math::vec4_t<u8> over_) :
				vertices(device_, 8uLL * sizeof(graphics::uivertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT),
				indices(device_, 12uLL * sizeof(u32), VK_BUFFER_USAGE_INDEX_BUFFER_BIT) {
				std::array<graphics::uivertex, 8> corners {};
				for (auto i = 0uz; i < corners.size(); ++i) {
					const auto x = (i & 1uz) != 0uz ? 1.F : 0.F;
					const auto y = (i & 2uz) != 0uz ? 1.F : 0.F;
					corners[i] = graphics::uivertex {
						math::vec2 { x * sceneSide, y * sceneSide }, i < 4uz ? under_ : over_, math::vec3 { x, y, 0.F }, 0u
					};
				}

				std::memcpy(vertices.words().data(), corners.data(), sizeof(corners));
				constexpr std::array<u32, 12> order { 0, 1, 2, 2, 1, 3, 4, 5, 6, 6, 5, 7 };
				std::ranges::copy(order, indices.words().begin());
			}

			HostBuffer vertices;
			HostBuffer indices;
			graphics::VertexBufferView vertexView {
				.stride = sizeof(graphics::uivertex), .size = 8z * static_cast<s64>(sizeof(graphics::uivertex)), .offset = 0z, .buffer = vertices.buffer.buffer
			};
			graphics::IndexBufferView indexView {
				.vertexIndexType = graphics::VertexIndexType::eU32, .size = 12z * sizeof(u32), .offset = 0z, .buffer = indices.buffer.buffer
			};
		};

		class UiGpu :
			public SceneGpu {
		protected:
			/** The BGRA texel at pixel (0, 0) of `renderTexels`. */
			Opt<u32> renderUi(ref<UiInputs> inputs_) {
				return renderTexels(inputs_).transform([](ref<const Vector<u32>> texels_) { return texels_[0]; });
			}

			/** Renders `inputs_` through the reflow fragment into a fresh target; its BGRA texels row by row, or None when a frame failed. */
			Opt<Vector<u32>> renderTexels(ref<UiInputs> inputs_, ref<const FrameSync> firstSync_ = noSync) {
				const ShaderReader reader { readShader };
				FlatImage white { device(), { 1.F, 1.F, 1.F, 1.F } };
				FlatImage target { device(), { 0.F, 0.F, 0.F, 0.F }, uiFormat, sceneSide };
				inputs_.defaultImage = white.view();

				mustAdd(registry, make_uptr<ReflowFragment>(makeUiEffect(reader), &inputs_));
				mustAdd(registry, make_uptr<UiReadbackBlock>());
				features.push_back(feature("editorUi"));
				features.push_back(feature("uiReadback"));

				auto out = HostBuffer { device(), uiBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
				ImportMap imports {};
				imports.emplace("target", ImportedResource { target.resource, contentSerial() });
				imports["target"].resource.views = target.views.get();
				imports.emplace("uiReadback", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { out.buffer.buffer }, .size = uiBytes }, contentSerial() });

				GraphRenderer renderer { Shape { "editor", { slot("ui"), slot("present") } }, registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
				for (auto frame = 0uL; frame < 2uL; ++frame) {
					if (not pump(renderer, frame, imports, Settings {}, frame == 0uL ? firstSync_ : noSync)) {
						return None;
					}
				}

				device()->vkDevice().waitIdle();
				return Vector<u32> { std::from_range, out.words() };
			}
		};

		[[nodiscard]] UiDraw fullDraw(const u32 first_) {
			return UiDraw { .firstIndex = first_, .indexCount = 6uL, .scissor = vk::Rect2D { { 0L, 0L }, { sceneSide, sceneSide } }, .imageView = 0uLL };
		}
	}

	TEST_F(UiGpu, OpaqueQuadWritesItsColour) {
		UiQuads quads { device(), { 255u, 128u, 0u, 255u }, { 0u, 0u, 0u, 0u } };
		UiInputs inputs { .vertices = &quads.vertexView, .indices = &quads.indexView, .opaque = { fullDraw(0uL) } };

		const auto texel = renderUi(inputs);
		ASSERT_TRUE(texel.has_value());
		// B8G8R8A8: byte 0 is blue
		EXPECT_EQ(*texel & 0xFFuL, 0uL);
		EXPECT_NEAR(static_cast<int>((*texel >> 8) & 0xFFuL), 128, 1);
		EXPECT_EQ((*texel >> 16) & 0xFFuL, 255uL);
		EXPECT_EQ((*texel >> 24) & 0xFFuL, 255uL);
	}

	TEST_F(UiGpu, AlphaQuadBlendsOverOpaque) {
		UiQuads quads { device(), { 255u, 0u, 0u, 255u }, { 0u, 0u, 255u, 128u } };
		UiInputs inputs { .vertices = &quads.vertexView, .indices = &quads.indexView, .opaque = { fullDraw(0uL) }, .alpha = { fullDraw(6uL) } };

		const auto texel = renderUi(inputs);
		ASSERT_TRUE(texel.has_value());
		EXPECT_NEAR(static_cast<int>(*texel & 0xFFuL), 128, 1);
		EXPECT_EQ((*texel >> 8) & 0xFFuL, 0uL);
		EXPECT_NEAR(static_cast<int>((*texel >> 16) & 0xFFuL), 127, 1);
		EXPECT_EQ((*texel >> 24) & 0xFFuL, 255uL);
	}

	TEST_F(UiGpu, GradientBlendsLikeHsv) {
		constexpr auto side = static_cast<float>(sceneSide);
		const math::Extent2f32 full { side, side, 0.F, 0.F };
		const auto white = color { 255.F, 255.F, 255.F, 255.F };
		const auto red = color { 255.F, 0.F, 0.F, 255.F };
		const auto clear = color { 0.F, 0.F, 0.F, 0.F };
		const auto black = color { 0.F, 0.F, 0.F, 255.F };
		reflow::ReflowCommandBuffer records {};
		records.pushRootScissor(full);
		records.pushScissor(full);
		// the colour area of the picker: saturation from left to right, value over it from top to bottom
		records.drawQuad({ 0.F, 0.F }, { side, 0.F }, { side, side }, { 0.F, side }, { white, red, red, white });
		records.drawQuad({ 0.F, 0.F }, { side, 0.F }, { side, side }, { 0.F, side }, { clear, clear, black, black });
		records.pushRootScissor(full);

		UiInputs inputs {};
		FrameSync sync { .waits = {}, .waitStages = {}, .signals = {} };
		ReflowCapture capture { device() };
		capture.fill(targetKey, records, inputs, sync);

		const auto texels = renderTexels(inputs);
		ASSERT_TRUE(texels.has_value());
		const auto expectTexel = [&](const u32 x_, const u32 y_, const int r_, const int g_, const int b_) {
			const auto texel = (*texels)[y_ * sceneSide + x_];
			EXPECT_NEAR(static_cast<int>((texel >> 16) & 0xFFuL), r_, 3) << x_ << ", " << y_;
			EXPECT_NEAR(static_cast<int>((texel >> 8) & 0xFFuL), g_, 3) << x_ << ", " << y_;
			EXPECT_NEAR(static_cast<int>(texel & 0xFFuL), b_, 3) << x_ << ", " << y_;
		};
		expectTexel(sceneSide / 2uL, sceneSide / 2uL, 125, 62, 62);
		expectTexel(0uL, sceneSide / 2uL, 125, 125, 125);
		expectTexel(sceneSide - 1uL, 0uL, 255, 0, 0);
		for (auto x = 0uL; x < sceneSide; ++x) {
			expectTexel(x, sceneSide - 1uL, 0, 0, 0);
		}
	}

	TEST_F(UiGpu, FillAppendsImageSemaphoreWait) {
		const auto semaphore = device()->vkDevice().createSemaphore({});
		reflow::ReflowCommandBuffer records {};
		const math::Extent2f32 full { static_cast<float>(sceneSide), static_cast<float>(sceneSide), 0.F, 0.F };
		records.pushRootScissor(full);
		records.pushScissor(full);
		records.drawRect({ 0.F, 0.F }, { static_cast<float>(sceneSide), static_cast<float>(sceneSide) }, { 255u, 128u, 0u, 255u });
		records.pushRootScissor(full);
		records._imageWait.push_back(static_cast<VkSemaphore>(semaphore));

		UiInputs inputs {};
		FrameSync sync { .waits = {}, .waitStages = {}, .signals = {} };
		{
			ReflowCapture capture { device() };
			capture.fill(targetKey, records, inputs, sync);

			ASSERT_EQ(sync.waits.size(), 1uz);
			EXPECT_EQ(sync.waits[0], semaphore);
			ASSERT_EQ(sync.waitStages.size(), 1uz);
			EXPECT_EQ(sync.waitStages[0], vk::PipelineStageFlags2 { vk::PipelineStageFlagBits2::eFragmentShader });
			ASSERT_EQ(inputs.opaque.size(), 1uz);
			EXPECT_TRUE(inputs.alpha.empty());
		}

		// the frame waits the semaphore once: an empty submit signals it first, and a retry must not wait it again
		FrameSync signal { .waits = {}, .waitStages = {}, .signals = { semaphore } };
		{
			concurrent::SpinLock submit { device()->graphicsQueue()->submitMutex() };
			signal.submit(device()->graphicsQueue()->vkQueue());
		}

		UiQuads quads { device(), { 255u, 128u, 0u, 255u }, { 0u, 0u, 0u, 0u } };
		UiInputs driven { .vertices = &quads.vertexView, .indices = &quads.indexView, .opaque = { fullDraw(0uL) } };
		const FrameSync waiting { .waits = { semaphore }, .waitStages = {}, .signals = {} };
		const auto texel = renderTexels(driven, waiting);
		ASSERT_TRUE(texel.has_value());
		EXPECT_EQ((*texel)[0] & 0xFF00uL, 128uL << 8);
		device()->vkDevice().destroySemaphore(semaphore);
	}

	TEST_F(UiGpu, ScissorClipsToLeftHalf) {
		constexpr auto side = static_cast<float>(sceneSide);
		const math::Extent2f32 full { side, side, 0.F, 0.F };
		reflow::ReflowCommandBuffer records {};
		records.pushRootScissor(full);
		records.pushScissor(full);
		records.drawRect({ 0.F, 0.F }, { side, side }, { 255u, 0u, 0u, 255u });
		records.pushScissor(math::Extent2f32 { side / 2.F, side, 0.F, 0.F });
		records.drawRect({ 0.F, 0.F }, { side, side }, { 0u, 0u, 255u, 255u });
		[[maybe_unused]] const auto popped = records.popScissor();
		records.pushRootScissor(full);

		UiInputs inputs {};
		FrameSync sync { .waits = {}, .waitStages = {}, .signals = {} };
		ReflowCapture capture { device() };
		capture.fill(targetKey, records, inputs, sync);

		ASSERT_EQ(inputs.opaque.size(), 2uz);
		EXPECT_EQ(inputs.opaque[0].scissor.extent.width, sceneSide);
		EXPECT_EQ(inputs.opaque[1].scissor.extent.width, sceneSide / 2uL);

		const auto texels = renderTexels(inputs);
		ASSERT_TRUE(texels.has_value());
		// B8G8R8A8: byte 0 is blue, byte 2 red; the left half is blue, the right half stays red
		EXPECT_EQ((*texels)[0] & 0xFFFFFFuL, 0x0000FFuL);
		EXPECT_EQ((*texels)[sceneSide - 1uL] & 0xFFFFFFuL, 0xFF0000uL);
	}

	TEST_F(UiGpu, WindowScissorPopClosesItsSpan) {
		constexpr auto side = static_cast<float>(sceneSide);
		const math::Extent2f32 full { side, side, 0.F, 0.F };
		// the sequence ReflowCapture records a window with: no root scissor below the window's own
		reflow::ReflowCommandBuffer records {};
		records.pushScissor(full);
		records.drawRect({ 0.F, 0.F }, { side, side }, { 255u, 0u, 0u, 255u });
		[[maybe_unused]] const auto popped = records.popScissor();

		UiInputs inputs {};
		FrameSync sync { .waits = {}, .waitStages = {}, .signals = {} };
		ReflowCapture capture { device() };
		capture.fill(targetKey, records, inputs, sync);

		ASSERT_EQ(inputs.opaque.size(), 1uz);
		EXPECT_EQ(inputs.opaque[0].scissor.extent.width, sceneSide);
	}

	TEST_F(UiGpu, ScissorOffWindowIsClampedIntoIt) {
		constexpr auto side = static_cast<float>(sceneSide);
		const math::Extent2f32 full { side, side, 0.F, 0.F };
		reflow::ReflowCommandBuffer records {};
		records.pushRootScissor(full);
		// a widget hanging half off the left edge: VUID-vkCmdSetScissor-x-00595 forbids the negative offset
		records.pushScissor(math::Extent2f32 { side, side, -side / 2.F, 0.F });
		records.drawRect({ 0.F, 0.F }, { side, side }, { 0u, 0u, 255u, 255u });
		[[maybe_unused]] const auto popped = records.popScissor();
		records.pushRootScissor(full);

		UiInputs inputs {};
		FrameSync sync { .waits = {}, .waitStages = {}, .signals = {} };
		ReflowCapture capture { device() };
		capture.fill(targetKey, records, inputs, sync);

		ASSERT_EQ(inputs.opaque.size(), 1uz);
		EXPECT_GE(inputs.opaque[0].scissor.offset.x, 0);
		EXPECT_GE(inputs.opaque[0].scissor.offset.y, 0);
		EXPECT_EQ(inputs.opaque[0].scissor.extent.width, sceneSide / 2uL);
		EXPECT_TRUE(renderTexels(inputs).has_value());
	}

	TEST_F(UiGpu, FractionalScissorRoundsOutward) {
		constexpr auto side = static_cast<float>(sceneSide);
		const math::Extent2f32 full { side, side, 0.F, 0.F };
		reflow::ReflowCommandBuffer records {};
		records.pushRootScissor(full);
		// a row inside a scroll box at a fractional offset: [2.6, 13.2) must keep its last partial pixel row 13
		records.pushScissor(math::Extent2f32 { 10.6F, 10.6F, 2.6F, 2.6F });
		records.drawRect({ 0.F, 0.F }, { side, side }, { 0u, 0u, 255u, 255u });
		[[maybe_unused]] const auto popped = records.popScissor();
		records.pushRootScissor(full);

		UiInputs inputs {};
		FrameSync sync { .waits = {}, .waitStages = {}, .signals = {} };
		ReflowCapture capture { device() };
		capture.fill(targetKey, records, inputs, sync);

		ASSERT_EQ(inputs.opaque.size(), 1uz);
		const auto& scissor = inputs.opaque[0].scissor;
		EXPECT_EQ(scissor.offset.x, 2);
		EXPECT_EQ(scissor.offset.y, 2);
		EXPECT_EQ(scissor.extent.width, 12uL);
		EXPECT_EQ(scissor.extent.height, 12uL);
	}

	TEST_F(UiGpu, FractionalNegativeScissorKeepsItsFarEdge) {
		constexpr auto side = static_cast<float>(sceneSide);
		const math::Extent2f32 full { side, side, 0.F, 0.F };
		reflow::ReflowCommandBuffer records {};
		records.pushRootScissor(full);
		// scrolled partly above the window: [-3.4, 7.2) keeps pixel rows 0..7
		records.pushScissor(math::Extent2f32 { 10.6F, 10.6F, -3.4F, -3.4F });
		records.drawRect({ 0.F, 0.F }, { side, side }, { 0u, 0u, 255u, 255u });
		[[maybe_unused]] const auto popped = records.popScissor();
		records.pushRootScissor(full);

		UiInputs inputs {};
		FrameSync sync { .waits = {}, .waitStages = {}, .signals = {} };
		ReflowCapture capture { device() };
		capture.fill(targetKey, records, inputs, sync);

		ASSERT_EQ(inputs.opaque.size(), 1uz);
		const auto& scissor = inputs.opaque[0].scissor;
		EXPECT_EQ(scissor.offset.x, 0);
		EXPECT_EQ(scissor.offset.y, 0);
		EXPECT_EQ(scissor.extent.width, 8uL);
		EXPECT_EQ(scissor.extent.height, 8uL);
	}

	TEST_F(UiGpu, ImageChangeSplitsRuns) {
		constexpr auto side = static_cast<float>(sceneSide);
		const math::Extent2f32 full { side, side, 0.F, 0.F };
		FlatImage red { device(), { 1.F, 0.F, 0.F, 1.F } };
		FlatImage green { device(), { 0.F, 1.F, 0.F, 1.F } };
		graphics::Texture left {};
		graphics::Texture right {};
		left.vkView() = std::bit_cast<VkImageView>(red.view());
		right.vkView() = std::bit_cast<VkImageView>(green.view());

		reflow::ReflowCommandBuffer records {};
		records.pushRootScissor(full);
		records.pushScissor(full);
		const auto quad = [&](const float x0_, const float x1_, ref<graphics::Texture> image_) {
			records.drawImage(
				{ x0_, 0.F }, { 0.F, 0.F }, { x1_, 0.F }, { 1.F, 0.F }, { x1_, side }, { 1.F, 1.F }, { x0_, side }, { 0.F, 1.F }, &image_,
				reflow::ImageDrawOptions { .alpha = reflow::ReflowAlphaMode::eNone, .tint = { 255u, 255u, 255u, 255u } }
			);
		};
		quad(0.F, side / 2.F, left);
		quad(side / 2.F, side, right);
		records.pushRootScissor(full);

		UiInputs inputs {};
		FrameSync sync { .waits = {}, .waitStages = {}, .signals = {} };
		ReflowCapture capture { device() };
		capture.fill(targetKey, records, inputs, sync);

		// opaque images land in the alpha capture (legacy `drawImageAsync` picks the capture inverted)
		auto runs = inputs.opaque;
		runs.append_range(inputs.alpha);
		ASSERT_EQ(runs.size(), 2uz);
		EXPECT_EQ(runs[0].imageView, red.view());
		EXPECT_EQ(runs[1].imageView, green.view());

		const auto texels = renderTexels(inputs);
		left.vkView() = nullptr;
		right.vkView() = nullptr;
		ASSERT_TRUE(texels.has_value());
		EXPECT_EQ((*texels)[0] & 0xFFFFFFuL, 0xFF0000uL);
		EXPECT_EQ((*texels)[sceneSide - 1uL] & 0xFFFFFFuL, 0x00FF00uL);
	}

	TEST_F(UiGpu, FillRecordsIntoTheTargetsRetainedBuffer) {
		const auto window = make_sptr<reflow::Window>();
		window->setClientSize({ static_cast<float>(sceneSide), static_cast<float>(sceneSide) });
		window->getLayoutState().layoutSize = { static_cast<float>(sceneSide), static_cast<float>(sceneSide) };

		ReflowCapture capture { device() };
		auto& retained = capture.recordsOf(targetKey);
		for (auto i = 0uz; i < 100uz; ++i) {
			retained.drawRect({ 0.F, 0.F }, { 1.F, 1.F }, { 255u, 0u, 0u, 128u });
		}
		const auto capacity = retained._alpha.vertices.capacity();
		ASSERT_GT(capacity, 0uz);

		UiInputs inputs {};
		FrameSync sync {};
		capture.fill(targetKey, *window, inputs, sync);

		// the fill reset the target's buffer and kept its storage; a local buffer would leave the old frame in place
		EXPECT_EQ(retained._alpha.vertices.size(), 0uz);
		EXPECT_EQ(retained._alpha.vertices.capacity(), capacity);
		EXPECT_EQ(capture.rings(), 1uz);
	}

	TEST_F(UiGpu, ReleaseFreesTheRing) {
		const auto otherKey = engine::render::generate_render_target_key();
		reflow::ReflowCommandBuffer records {};
		const math::Extent2f32 full { static_cast<float>(sceneSide), static_cast<float>(sceneSide), 0.F, 0.F };
		records.pushRootScissor(full);
		records.pushScissor(full);
		records.drawRect({ 0.F, 0.F }, { static_cast<float>(sceneSide), static_cast<float>(sceneSide) }, { 255u, 128u, 0u, 255u });
		records.pushRootScissor(full);

		UiInputs inputs {};
		FrameSync sync {};
		ReflowCapture capture { device() };
		capture.fill(targetKey, records, inputs, sync);
		capture.fill(otherKey, records, inputs, sync);
		ASSERT_EQ(capture.rings(), 2uz);

		capture.release(targetKey);
		EXPECT_EQ(capture.rings(), 1uz);
		// a key without a ring is a no-op
		capture.release(targetKey);
		EXPECT_EQ(capture.rings(), 1uz);
	}

	TEST_F(UiGpu, TargetRestsInTheRequestedLayout) {
		const ShaderReader reader { readShader };
		const auto restingOf = [&](const vk::ImageLayout layout_) {
			UiInputs inputs {};
			const ReflowFragment fragment { makeUiEffect(reader), &inputs };
			Declaration decl { .presentTarget = layout_ == vk::ImageLayout::ePresentSrcKHR };
			BlockBuilder builder { decl };
			fragment.declare(builder);
			const auto target = std::ranges::find(decl.resources, StringView { "target" }, &DeclaredResource::name);
			return target != decl.resources.end() ? target->resting : None;
		};

		const auto present = restingOf(vk::ImageLayout::ePresentSrcKHR);
		ASSERT_TRUE(present.has_value());
		EXPECT_EQ(present->layout, vk::ImageLayout::ePresentSrcKHR);
		EXPECT_EQ(present->access, Access::ePresent);
		const auto offscreen = restingOf(vk::ImageLayout::eShaderReadOnlyOptimal);
		ASSERT_TRUE(offscreen.has_value());
		EXPECT_EQ(offscreen->layout, vk::ImageLayout::eShaderReadOnlyOptimal);
	}

	TEST_F(UiGpu, EditorShapeCompiles) {
		const ShaderReader reader { readShader };
		auto spec = makeEditorRendererSpec("Editor-Renderer", reader, device());
		spec.blocks(registry);
		features = spec.features;

		FlatImage target { device(), { 0.F, 0.F, 0.F, 0.F }, uiFormat, sceneSide };
		ImportMap imports {};
		imports.emplace("target", ImportedResource { target.resource, contentSerial() });
		imports["target"].resource.views = target.views.get();

		GraphRenderer renderer { std::move(spec.shape), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		for (auto frame = 0uL; frame < 2uL; ++frame) {
			ASSERT_TRUE(pump(renderer, frame, imports));
		}
		device()->vkDevice().waitIdle();
	}
}
