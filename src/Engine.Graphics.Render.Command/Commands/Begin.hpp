#pragma once
#include "Engine.Graphics.Render.Command/RenderCommand.hpp"

namespace hg::engine::render::cmd {
    class BeginRCmd :
        public RenderCommand {
    public:
        constexpr BeginRCmd() noexcept = default;

        constexpr ~BeginRCmd() noexcept = default;

    };
}
