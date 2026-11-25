#pragma once

#include "../Mesh/MeshSubPass.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Compile;
import Engine.Accel.Pass;
import Engine.Graphics;
import Engine.Graphics.RenderGraph.Legacy;
import Engine.Graphics.Scene.Model;
#endif

namespace hg::engine::render {
	class TmpDirectionalShadowPass :
		public MeshSubPass {
	public:
		using this_type = TmpDirectionalShadowPass;

	public:
		TmpDirectionalShadowPass();

		~TmpDirectionalShadowPass() override;

	private:
		smr<graphics::material::MaterialEffect> _effect;
		smr<const accel::GraphicsPass> _pass;
		accel::EffectCompileResult _compiled;
		vk::Semaphore _tmpSemaphore;

		uptr<graphics::StorageBufferView> _staticInstanceView;
		uptr<graphics::StorageBufferView> _sceneLightView;
		uptr<graphics::StorageBufferView> _sceneShadowView;

		nmpt<const graphics::scene::DirectionalLightModel> _dirLightModel;
		smr<graphics::Texture> _dirShadowMap;
		smr<graphics::TextureView> _dirShadowCascades[4];
		smr<graphics::Framebuffer> _framebuffer[4];

		struct Resources {
			graph::legacy::Subscribed<graph::legacy::SymbolizedResource> inSceneView;
			graph::legacy::Observed<graph::legacy::SymbolizedResource> outDirShadows;
		} _resources;

	public:
		void setup(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

		void destroy() noexcept override;

		void declareOutputs(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

		void declareInputs(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

	public:
		void iterate(cref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

		void resolve() noexcept override;

		void execute(cref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;
	};
}
