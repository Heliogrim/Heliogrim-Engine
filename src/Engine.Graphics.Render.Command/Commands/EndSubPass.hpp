#pragma once
#include "../RenderCommand.hpp"

namespace hg::engine::render::cmd {
    class EndSubPassRCmd :
        public RenderCommand {
    public:
        constexpr EndSubPassRCmd() noexcept = default;

        constexpr ~EndSubPassRCmd() noexcept = default;

    };
}
