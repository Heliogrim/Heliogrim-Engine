#include "DxPassCompiler.hpp"

using namespace hg::engine::accel;
using namespace hg;

DxPassCompiler::DxPassCompiler() = default;

DxPassCompiler::~DxPassCompiler() = default;

smr<const AccelerationPipeline> DxPassCompiler::compile(
    cref<smr<const EffectSpecification>> specifications_,
    mref<smr<AccelerationPipeline>> source_,
    ref<const PipelineArtifact> artifact_,
    ptr<CreationFeedback> feedback_
) const {
    return nullptr;
}
