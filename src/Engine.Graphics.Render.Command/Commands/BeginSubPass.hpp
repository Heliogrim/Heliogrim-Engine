#pragma once
#include "Structs.hpp"
#include "../RenderCommand.hpp"

namespace hg::engine::render::cmd {
    class BeginSubPassRCmd :
        public RenderCommand {
    public:
        constexpr BeginSubPassRCmd(BeginSubPassStruct data_) noexcept :
            data(std::move(data_)) {}

        constexpr ~BeginSubPassRCmd() noexcept = default;

    private:
    public:
        BeginSubPassStruct data;

    };
}
