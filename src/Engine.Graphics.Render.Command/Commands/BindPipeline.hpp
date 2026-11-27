#pragma once

#include "Engine.Graphics.Render.Command/RenderCommand.hpp"
#include "Engine.Graphics.Render.Command/RenderResource.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pipeline;
#endif

namespace hg::engine::render::cmd {
    enum class BindPipelineFeatureSet {
        eCompute,
        eGraphics
    };

    class BindPipelineRCmd :
        public RenderCommand {
    public:
        using this_type = BindPipelineRCmd;

    public:
        constexpr BindPipelineRCmd(
            mref<smr<const accel::AccelerationPipeline>> pipeline_,
            const BindPipelineFeatureSet featureSet_
        ) noexcept :
            pipeline(std::move(pipeline_)),
            featureSet(featureSet_) {}

        ~BindPipelineRCmd() noexcept = default;

    private:
    public:
        smr<const accel::AccelerationPipeline> pipeline;
        BindPipelineFeatureSet featureSet;

    };

    /** Binds a pipeline the caller keeps alive until the command buffer is consumed. */
    class BindPipelineRefRCmd :
        public RenderCommand {
    public:
        using this_type = BindPipelineRefRCmd;

    public:
        constexpr BindPipelineRefRCmd(
            nmpt<const accel::AccelerationPipeline> pipeline_,
            const BindPipelineFeatureSet featureSet_
        ) noexcept :
            pipeline(pipeline_),
            featureSet(featureSet_) {}

    public:
        nmpt<const accel::AccelerationPipeline> pipeline;
        BindPipelineFeatureSet featureSet;
    };
}
