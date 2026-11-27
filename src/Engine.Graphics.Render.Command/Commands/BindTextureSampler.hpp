#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
#endif

namespace hg::engine::graphics {
    class TextureSampler;
}

namespace hg::engine::render::cmd {
    class BindTextureSamplerRCmd :
        public RenderCommand {
    public:
        constexpr BindTextureSamplerRCmd(
            mref<accel::lang::SymbolId> symbolId_,
            mref<nmpt<const graphics::TextureSampler>> textureSampler_
        ) noexcept :
            RenderCommand(),
            _symbolId(std::move(symbolId_)),
            _textureSampler(std::move(textureSampler_)) {}

        constexpr ~BindTextureSamplerRCmd() noexcept = default;

    private:
    public:
        accel::lang::SymbolId _symbolId;
        const nmpt<const graphics::TextureSampler> _textureSampler;

    };
}
