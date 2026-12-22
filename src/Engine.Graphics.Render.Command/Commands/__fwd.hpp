#pragma once

namespace hg::engine::render::cmd {
    class RenderCommand;
    /**/
    class BeginRCmd;
    class BeginAccelerationPassRCmd;
    class BeginSubPassRCmd;
    class NextSubpassRCmd;
    class EndSubPassRCmd;
    class EndAccelerationPassRCmd;
    class EndRCmd;
    /**/
    class BindPipelineRCmd;
    class BindPipelineRefRCmd;
    class BindResourceTableRCmd;
    /**/
    class BindIndexBufferRCmd;
    class BindSkeletalMeshRCmd;
    class BindStaticMeshRCmd;
    class BindStorageBufferRCmd;
    class BindTextureRCmd;
    class BindTextureSamplerRCmd;
    class BindUniformBufferRCmd;
    class BindVertexBufferRCmd;
    /**/
    class DrawMeshRCmd;
    class DrawSkeletalMeshRCmd;
    class DrawDispatchRCmd;
    class DrawDispatchIndirectRCmd;
    class DispatchRCmd;
    class DispatchIndirectRCmd;
    class BeginRenderingRCmd;
    class EndRenderingRCmd;
    class BarrierRCmd;
    /**/
    class LambdaRCmd;
    /**/
    class AttachResourceRCmd;
    /**/
    class BindImageRCmd;
    class BindMaterialImageRCmd;
    class BindBufferRCmd;
    class BindSamplerRCmd;
    class BindUniformDataRCmd;
    class PushConstantsRCmd;
    class CopyRCmd;
    class CopyBufferRCmd;
    class BlitRCmd;
    class ScissorRCmd;
    class UploadBufferRCmd;
    class FillBufferRCmd;
    class DrawIndexedIndirectCountRCmd;
    class ResetTimestampsRCmd;
    class WriteTimestampRCmd;
}

/* Forwarded Resource Declarations */

namespace hg::engine::graphics {
    class Mesh;
    class TimestampPool;
    class IndexBufferView;
    class VertexBufferView;
}
