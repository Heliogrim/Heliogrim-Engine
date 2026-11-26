#pragma once
#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::cmd {
    class DrawDispatchIndirectRCmd :
        public RenderCommand {
    public:
        using this_type = DrawDispatchIndirectRCmd;

    public:
        constexpr DrawDispatchIndirectRCmd(
            const vk::Buffer buffer_,
            const u64 offset_,
            const u32 count_,
            const bool indexedPrimitive_
        ) noexcept :
            buffer(buffer_),
            offset(offset_),
            count(count_),
            indexedPrimitive(indexedPrimitive_) {}

        constexpr ~DrawDispatchIndirectRCmd() noexcept override = default;

    public:
        const vk::Buffer buffer;
        const u64 offset;
        const u32 count;
        const bool indexedPrimitive;

    public:
        void operator()(
            ptr<RenderCommandTranslator::State> state_,
            ptr<RenderCommandTranslator> translator_
        ) const noexcept override;
    };
}
