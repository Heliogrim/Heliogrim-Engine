#pragma once

#include <Engine.Common/__macro.hpp>

#include "Component.hpp"

namespace hg::engine::render::graph::legacy {
    class macro_novtable RuntimeComponent :
        public InheritMeta<RuntimeComponent, Component> {
    public:
        using this_type = RuntimeComponent;

    protected:
        constexpr RuntimeComponent() noexcept = default;

    public:
        constexpr ~RuntimeComponent() noexcept override = default;
    };

    template <typename ComponentType_>
    concept IsRuntimeComponent = std::derived_from<ComponentType_, RuntimeComponent>;
}
