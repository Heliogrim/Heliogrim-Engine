#pragma once

#include "AccelerationSpecification.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.Types;
#endif

namespace hg::engine::accel {
	enum class BlendFactor : u8 {
		eZero,
		eOne,
		eSrcAlpha,
		eOneMinusSrcAlpha
	};

	enum class BlendOp : u8 {
		eAdd
	};

	struct AttachmentBlend {
		bool enabled = false;
		BlendFactor srcColor = BlendFactor::eOne;
		BlendFactor dstColor = BlendFactor::eZero;
		BlendOp colorOp = BlendOp::eAdd;
		BlendFactor srcAlpha = BlendFactor::eOne;
		BlendFactor dstAlpha = BlendFactor::eZero;
		BlendOp alphaOp = BlendOp::eAdd;
		u8 writeMask = 0xFu;

		[[nodiscard]] bool operator==(const AttachmentBlend&) const noexcept = default;
	};

	/**
	 * @details What the pass declares.
	 */
	struct RasterState {
		DepthCompareOp depthCompareOp = DepthCompareOp::eNever;

		StencilCompareOp stencilCompareOp = StencilCompareOp::eNever;
		StencilOp stencilFailOp = StencilOp::eKeep;
		StencilOp stencilPassOp = StencilOp::eKeep;
		StencilOp stencilDepthFailOp = StencilOp::eKeep;
		u32 stencilCompareMask = 0uL;
		u32 stencilWriteMask = 0uL;

		PrimitiveTopology topology = PrimitiveTopology::eTriangleList;
		FaceCulling culling = FaceCulling::eNone;
		FaceMode mode = FaceMode::eFill;
		FaceWinding winding = FaceWinding::eCcw;

		/** The graph compile emits exactly one entry per colour attachment, or none at all (so "empty" and "all defaulted" are never both in use). */
		Vector<AttachmentBlend> blend;

		[[nodiscard]] bool operator==(const RasterState&) const noexcept = default;
	};

	/**
	 * @details What the graph compile derives per pass.
	 *	The vertex input layout is not part of it, as linkVk derives it from the stages.
	 *	Depth bias is not expressed yet.
	 */
	// shortcut: no depth bias; add a RasterState field with the first v2 pass that needs it (shadows)
	struct FixedState {
		RasterState raster;
		/** In the pass's colour write declaration order. */
		Vector<graphics::TextureFormat> colorFormats;

		graphics::TextureFormat depthFormat = graphics::TextureFormat::eUndefined;
		graphics::TextureFormat stencilFormat = graphics::TextureFormat::eUndefined;
		u8 samples = 1u;
		/** Multiview: bit i renders view i; 0 = no multiview. */
		u32 viewMask = 0uL;

		[[nodiscard]] bool operator==(const FixedState&) const noexcept = default;
	};

	/** In-memory only; never written to disk. */
	[[nodiscard]] size_t hashOf(ref<const FixedState> state_) noexcept;
}
