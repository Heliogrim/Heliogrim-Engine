#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Pass;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Legacy;
import std;
#endif

namespace hg::engine::render {
    class Visualize :
        public graph::legacy::SubPass {
    private:
        std::map<smr<const graph::Symbol>, std::function<void()>> _available;
        smr<const graph::Symbol> _selected;

        struct Resources {
            graph::legacy::Subscribed<graph::legacy::SymbolizedResource> inOutSceneColor;
        } _resources;

    private:
        smr<const accel::AccelerationEffect> _effect;
        smr<const accel::GraphicsPass> _pass;
        accel::EffectCompileResult _compiled;
        smr<graphics::Framebuffer> _framebuffer;
        uptr<graphics::TextureView> _visTexView;
        uptr<graphics::TextureSampler> _sampler;
        vk::Semaphore _tmpSignal;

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
