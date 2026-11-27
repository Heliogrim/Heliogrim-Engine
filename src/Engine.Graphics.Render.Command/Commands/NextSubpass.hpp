#pragma once
#include "../RenderCommand.hpp"

namespace hg::engine::render::cmd {
    class NextSubpassRCmd :
        public RenderCommand {
    public:
        constexpr NextSubpassRCmd() noexcept = default;

        constexpr ~NextSubpassRCmd() noexcept = default;

    };
}
