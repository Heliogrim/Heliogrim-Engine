#pragma once

#include "../Mesh/MeshSubPass.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pass;
import Engine.Graphics;
import Engine.Graphics.RenderGraph.Legacy;
#endif

namespace hg::engine::render {
    class DummyProvider :
        public graph::legacy::SubPass {
    private:
        smr<graphics::Texture> _depthTexture;
        void* _tmpSignal;

        struct Resources {
            graph::legacy::Observed<graph::legacy::SymbolizedResource> outDepthTexture;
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
