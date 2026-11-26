#pragma once

#include "../RenderCommand.hpp"
#include "Structs.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::cmd {
	class DispatchRCmd final :
		public RenderCommand {
	public:
		constexpr DispatchRCmd(const u32 x_, const u32 y_, const u32 z_) noexcept :
			x(x_),
			y(y_),
			z(z_) {}

	public:
		u32 x;
		u32 y;
		u32 z;

		void operator()(
			ptr<RenderCommandTranslator::State> state_,
			ptr<RenderCommandTranslator> translator_
		) const noexcept override;
	};

	class DispatchIndirectRCmd final :
		public RenderCommand {
	public:
		constexpr DispatchIndirectRCmd(const vk::Buffer buffer_, const u64 offset_) noexcept :
			buffer(buffer_),
			offset(offset_) {}

	public:
		vk::Buffer buffer;
		u64 offset;

		void operator()(
			ptr<RenderCommandTranslator::State> state_,
			ptr<RenderCommandTranslator> translator_
		) const noexcept override;
	};

	class BeginRenderingRCmd final :
		public RenderCommand {
	public:
		BeginRenderingRCmd(mref<RenderingInfo> info_) noexcept :
			info(std::move(info_)) {}

	public:
		RenderingInfo info;

		void operator()(
			ptr<RenderCommandTranslator::State> state_,
			ptr<RenderCommandTranslator> translator_
		) const noexcept override;
	};

	class EndRenderingRCmd final :
		public RenderCommand {
	public:
		constexpr EndRenderingRCmd() noexcept = default;

		void operator()(
			ptr<RenderCommandTranslator::State> state_,
			ptr<RenderCommandTranslator> translator_
		) const noexcept override;
	};

	class BarrierRCmd final :
		public RenderCommand {
	public:
		BarrierRCmd(mref<BarrierInfo> barriers_) noexcept :
			barriers(std::move(barriers_)) {}

	public:
		BarrierInfo barriers;

		void operator()(
			ptr<RenderCommandTranslator::State> state_,
			ptr<RenderCommandTranslator> translator_
		) const noexcept override;
	};
}
