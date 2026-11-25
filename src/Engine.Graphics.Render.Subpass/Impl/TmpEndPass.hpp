#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Graphics;
import Engine.Graphics.RenderGraph.Legacy;
#endif

namespace hg::engine::render {
	class TmpEndPass :
		public graph::legacy::SubPass {
	public:
		TmpEndPass(vk::ImageLayout targetLayout_);

	private:
		vk::ImageLayout _targetLayout;
		void* _tmpSignal;

		struct Resources {
			graph::legacy::Subscribed<graph::legacy::SymbolizedResource> inOutSceneColor;
		} _resources;

	public:
		void destroy() noexcept override;

	public:
		void declareTransforms(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

	public:
		void iterate(cref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

		void resolve() noexcept override;

		void execute(cref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;
	};
}
