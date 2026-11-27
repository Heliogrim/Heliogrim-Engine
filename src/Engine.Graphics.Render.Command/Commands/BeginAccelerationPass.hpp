#pragma once
#include "Structs.hpp"
#include "../RenderCommand.hpp"

namespace hg::engine::render::cmd {
    class BeginAccelerationPassRCmd :
        public RenderCommand {
    public:
        constexpr BeginAccelerationPassRCmd(BeginAccelerationPassStruct data_) noexcept :
            data(std::move(data_)) {}

        constexpr ~BeginAccelerationPassRCmd() noexcept = default;

    private:
    public:
        BeginAccelerationPassStruct data;

    };
}
