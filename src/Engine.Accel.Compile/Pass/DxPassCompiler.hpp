#pragma once
#include "PassCompiler.hpp"

namespace hg::engine::accel {
    class DxPassCompiler final :
        public PassCompiler {
    public:
        using this_type = DxPassCompiler;

    public:
        DxPassCompiler();

        ~DxPassCompiler() override;

    public:
        smr<const AccelerationPipeline> compile(
            cref<smr<const class EffectSpecification>> specifications_,
            mref<smr<AccelerationPipeline>> source_,
            ref<const PipelineArtifact> artifact_,
            ptr<CreationFeedback> feedback_
        ) const override;
    };
}
