#pragma once

#include "../Mesh/MeshSubPass.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Compile;
import Engine.Accel.Pass;
import Engine.Graphics;
import Engine.Graphics.RenderGraph.Legacy;
#endif

namespace hg::engine::render {
    class TmpBrdfLutPass :
        public graph::legacy::SubPass {
    private:
        smr<const accel::AccelerationEffect> _effect;
        smr<const accel::GraphicsPass> _pass;
        accel::EffectCompileResult _compiled;
        smr<graphics::Framebuffer> _framebuffer;

        smr<graphics::Texture> _brdfLut;
        void* _tmpSignal;

        struct Resources {
            graph::legacy::Observed<graph::legacy::SymbolizedResource> outBrdfLutTexture;
        } _resources;

    public:
        void destroy() noexcept override;

    public:
        void declareOutputs(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

    public:
        void iterate(cref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

        void resolve() noexcept override;

        void execute(cref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;
    };
}
