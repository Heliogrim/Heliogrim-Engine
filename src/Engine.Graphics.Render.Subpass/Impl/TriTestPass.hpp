#pragma once

#include "../Mesh/MeshSubPass.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Pass;
import Engine.Graphics.RenderGraph.Legacy;
#endif

namespace hg::engine::render {
    class TriTestPass :
        public MeshSubPass {
    private:
        smr<const accel::AccelerationEffect> _effect;
        smr<const accel::GraphicsPass> _pass;
        accel::EffectCompileResult _compiled;
        smr<graphics::Framebuffer> _framebuffer;
        vk::Semaphore _tmpSignal;

        struct Resources {
            graph::legacy::Subscribed<graph::legacy::SymbolizedResource> sceneColor;
            graph::legacy::Subscribed<graph::legacy::SymbolizedResource> trDepthBuffer;
        } _resources;

    public:
        void destroy() noexcept override;

    public:
        void declareTransforms(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

        void declareOutputs(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

    public:
        void iterate(cref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

        void resolve() noexcept override;

        void execute(cref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;
    };
}
