#pragma once

#include <Engine.Common/__macro.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Scheduler;
#endif

namespace hg::engine::scheduler {
    class macro_novtable CompositeDispatcher {
    public:
        using task_type = task::TaskDelegate;
        using task_handle_type = non_owning_rptr<const task_type>;

    public:
        virtual ~CompositeDispatcher() = default;

        virtual void pushTask(
            const non_owning_rptr<const class Stage> stage_,
            mref<task_handle_type> task_
        ) = 0;
    };
}
