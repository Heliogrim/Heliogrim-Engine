#pragma once

#include <Engine.Common/Sal.hpp>
#include <Engine.Graphics/API/__vkFwd.hpp>

#include "../ReflowAlpha.hpp"
#include "../Font/Font.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::engine::reflow {
	struct ScissorSpan {
		u32 first;
		u32 last;
		u32 idx;
	};

	struct ImageSpan {
		u32 first;
		u32 last;
		u32 idx;
	};

	struct CaptureData {
		Vector<u32> indices;
		Vector<graphics::uivertex> vertices;

		Vector<ScissorSpan> scissorSpan;
		Vector<ImageSpan> imageSpan;

	public:
		void clear() noexcept {
			indices.clear();
			vertices.clear();

			scissorSpan.clear();
			imageSpan.clear();
		}

		void shrink_to_fit() noexcept {
			indices.shrink_to_fit();
			vertices.shrink_to_fit();

			scissorSpan.shrink_to_fit();
			imageSpan.shrink_to_fit();
		}
	};

	struct ImageDrawOptions {
		ReflowAlphaMode alpha = ReflowAlphaMode::eNone;
		color tint;
	};

	class ReflowCommandBuffer {
	public:
		using this_type = ReflowCommandBuffer;

		using layer_value_type = u16;
		using instance_value_type = u16;

	public:
		ReflowCommandBuffer() noexcept;

	public:
		void begin();

		void end();

		void reset(const bool free_ = false);

	public:
		Stack<math::Extent2f32> _scissorStack;

	private:
		[[nodiscard]] u32 ensureScissor();

	public:
		void pushRootScissor(cref<math::Extent2f32> scissor_);

		void pushScissor(cref<math::Extent2f32> scissor_);

		void pushIntersectScissor(cref<math::Extent2f32> scissor_);

		math::Extent2f32 popScissor();

	public:
		[[nodiscard]] bool scissorCull(cref<math::vec2> p_, float r_) const noexcept;

		[[nodiscard]] bool scissorCull(cref<math::vec2> off_, cref<math::vec2> size_) const noexcept;

		[[nodiscard]] bool scissorCull(cref<math::Extent2f32> rect_) const noexcept;

	private:
		u8 _maxLayer;
		u8 _layer;

	public:
		void pushLayer() noexcept;

		void pushLayer(const u8 count_) noexcept;

		void popLayer() noexcept;

		void popLayer(const u8 count_) noexcept;

		[[nodiscard]] u8 getCurrentMaxLayer() const noexcept;

		//private:
	public:
		CaptureData _opaque;
		CaptureData _alpha;

		Vector<math::Extent2f32> _scissors;

		Vector<nmpt<graphics::TextureLikeObject>> _images;
		Vector<_::VkSemaphore> _imageWait;
		Vector<_::VkSemaphore> _imageSignal;

	private:
		[[nodiscard]] bool isAnyAlpha(std::span<graphics::uivertex> vertices_) const noexcept;

		/** The capture to append to in paint order: `_opaque` only while no alpha geometry precedes it. */
		[[nodiscard]] ref<CaptureData> captureFor(const bool opaque_) noexcept;

		[[nodiscard]] u32 encodeLayerAndInstance(const layer_value_type layer_, const instance_value_type instance_);

	public:
		[[nodiscard]] constexpr static u32 maxRenderLayers() noexcept {
			return (std::numeric_limits<layer_value_type>::max)();
		}

		[[nodiscard]] constexpr static u32 maxInstancesPerLayer() noexcept {
			return (std::numeric_limits<instance_value_type>::max)();
		}

	public:
		void drawLine(math::vec2 p0_, math::vec2 p1_, const float strength_);

		void drawTriangle(math::vec2 p0_, math::vec2 p1_, math::vec2 p2_, cref<color> color_);

		void drawTriangleLine(
			math::vec2 p0_,
			math::vec2 p1_,
			math::vec2 p2_,
			cref<color> color_,
			const float strength_
		);

		void drawQuad(math::vec2 p0_, math::vec2 p1_, math::vec2 p2_, math::vec2 p3_, cref<color> color_);

		/** Two triangles, so exact only when the colour changes along one axis. */
		void drawQuad(
			math::vec2 p0_,
			math::vec2 p1_,
			math::vec2 p2_,
			math::vec2 p3_,
			ref<const Array<color, 4>> colors_
		);

		void drawQuadLine(
			math::vec2 p0_,
			math::vec2 p1_,
			math::vec2 p2_,
			math::vec2 p3_,
			cref<color> color_,
			const float strength_
		);

		void drawRect(math::vec2 min_, math::vec2 max_, cref<color> color_);

		void drawRectLine(math::vec2 min_, math::vec2 max_, cref<color> color_, const float strength_);

		void drawArc(
			math::vec2 pos_,
			const float radius_,
			const float fromTheta_,
			const float toTheta_,
			cref<color> color_
		);

	public:
		/** pos_ is the left end of the baseline */
		void drawText(
			math::vec2 pos_,
			cref<string_view> text_,
			_In_ ref<Font> font_,
			const float fontSize_,
			cref<color> color_
		);

		void drawImage(
			math::vec2 p0_,
			math::vec2 uv0_,
			math::vec2 p1_,
			math::vec2 uv1_,
			math::vec2 p2_,
			math::vec2 uv2_,
			math::vec2 p3_,
			math::vec2 uv3_,
			nmpt<graphics::TextureLikeObject> image_,
			ImageDrawOptions options_
		);

		void drawImageAsync(
			math::vec2 p0_,
			math::vec2 uv0_,
			math::vec2 p1_,
			math::vec2 uv1_,
			math::vec2 p2_,
			math::vec2 uv2_,
			math::vec2 p3_,
			math::vec2 uv3_,
			nmpt<graphics::TextureLikeObject> image_,
			_::VkSemaphore wait_,
			_::VkSemaphore signal_,
			ImageDrawOptions options_
		);
	};
}
