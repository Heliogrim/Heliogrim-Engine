#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Compile;
import Engine.Accel.Pass;
import Engine.Graphics;
import Engine.Graphics.Loader;
import Engine.Graphics.Material;
import Engine.Graphics.RenderGraph.Legacy;
#endif

namespace hg::engine::render {
    class SkyBoxPass :
        public graph::legacy::SubPass {
    public:
        using this_type = SkyBoxPass;

    private:
        smr<graphics::MaterialResource> _material;
        graphics::material::MaterialEffect _materialEffect;
        smr<const accel::GraphicsPass> _pass;
        accel::EffectCompileResult _compiled;
        uptr<graphics::TextureSampler> _sampler;
        graphics::Buffer _cameraBuffer;
        uptr<graphics::UniformBufferView> _cameraBufferView;
        smr<graphics::Framebuffer> _framebuffer;
        vk::Semaphore _tmpSignal;

        struct Resources {
            graph::legacy::Subscribed<graph::legacy::SymbolizedResource> inSceneDepth;
            graph::legacy::Subscribed<graph::legacy::SymbolizedResource> inOutSceneColor;
        } _resources;

    public:
        void setup(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

        void destroy() noexcept override;

    public:
        void declareTransforms(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

        void declareInputs(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

    public:
        void iterate(cref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;

        void resolve() noexcept override;

        void execute(cref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept override;
    };
}
