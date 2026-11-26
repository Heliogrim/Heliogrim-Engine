#pragma once

#include "AccelerationPipeline.hpp"

namespace hg::engine::accel {
    class ComputePipeline :
        public InheritMeta<ComputePipeline, AccelerationPipeline> {
    public:
        using this_type = ComputePipeline;

    public:
        explicit ComputePipeline(mref<smr<const AccelerationEffect>> effect_) noexcept :
            InheritMeta(std::move(effect_)) {}

        ~ComputePipeline() override = default;
    };
}
