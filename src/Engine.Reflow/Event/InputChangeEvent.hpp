#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Event;
#endif

namespace hg::engine::reflow {
    class Widget;
}

namespace hg::engine::reflow {
    enum class InputChangePhase : u8 {
        eLive,
        eCommit,
        eCancel
    };

    class InputChangeEvent :
        public StatelessEvent {
    public:
        using this_type = InputChangeEvent;

    public:
        inline static constexpr event_type_id typeId { "InputChangeEvent"_typeId };

    public:
        explicit InputChangeEvent(ref<const SharedPtr<Widget>> widget_, const InputChangePhase phase_ = InputChangePhase::eCommit) noexcept;

        ~InputChangeEvent() noexcept override = default;

    public:
        SharedPtr<Widget> target;
        InputChangePhase phase;
    };
}
