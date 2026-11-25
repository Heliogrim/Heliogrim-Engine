#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Graphics;
import Engine.Graphics.Loader;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Legacy;
import Engine.Graphics.Scene;
import std;
#endif

namespace hg::engine::render::legacy {
    class RenderPassState final {
    public:
        using this_type = RenderPassState;

    public:
        ~RenderPassState() noexcept = default;

    public:
        /* Global Resources */
        smr<graphics::cache::LocalCacheCtrl> _gfxCache;
        smr<graphics::memory::LocalPooledAllocator> _gfxAllocator;

    public:
        /* Scene Resources */
        smr<const graphics::scene::SceneView> _sceneView;

    public:
        /* Scoped / Local Resources */
        //pipeline::State _structuredState;
        std::map<smr<const graph::Symbol>, smr<void>> _boundTargets;
        graph::legacy::SymbolContext _symbolContext;

    public:
        [[nodiscard]] cref<graph::legacy::SymbolContext> rootSymbolContext() const noexcept {
            return _symbolContext;
        }

        [[nodiscard]] ref<graph::legacy::SymbolContext> rootSymbolContext() noexcept {
            return _symbolContext;
        }
    };
}
