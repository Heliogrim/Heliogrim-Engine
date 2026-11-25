#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::graph::legacy {
    class ScopedSymbolContext;
}

namespace hg::engine::render::graph::legacy {
    class SubPass {
    public:
        using this_type = SubPass;

    public:
        constexpr SubPass() noexcept = default;

        constexpr virtual ~SubPass() noexcept = default;

    public:
        virtual void setup(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept;

        virtual void destroy() noexcept;

    public:
        virtual void declareOutputs(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept;

        virtual void declareTransforms(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept;

        virtual void declareInputs(ref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept;

    public:
        virtual void iterate(cref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept = 0;

        virtual void resolve() noexcept = 0;

        virtual void execute(cref<graph::legacy::ScopedSymbolContext> symCtx_) noexcept = 0;
    };
}
