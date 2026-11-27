#pragma once

#include "VkCmdMgr.hpp"
#include "VkNativeBatch.hpp"
#include "VkScopedCmdMgr.hpp"
#include "VkResourceTable.hpp"
#include "VkScopedResourceTable.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.Render.Command;
#endif

namespace hg::driver::vk {
    class VkRCmdTranslator final :
        public engine::render::cmd::RenderCommandTranslator {
    public:
        using this_type = VkRCmdTranslator;
        using base_type = engine::render::cmd::RenderCommandTranslator;

    public:
        [[nodiscard]] uptr<engine::render::cmd::NativeBatch> operator()(
            const ptr<const engine::render::cmd::RenderCommandBuffer> commands_
        ) noexcept override;

        [[nodiscard]] uptr<engine::render::cmd::NativeBatch> operator()(
            const ptr<const engine::render::cmd::RenderCommandBuffer> commands_,
            mref<uptr<engine::render::cmd::NativeBatch>> reuse_
        ) noexcept override;

    public:
        /** Records into the caller-owned command buffer of `target_` (a `VkTarget`); the table backing the bound descriptor sets is stored in `target_`. */
        void record(
            const ptr<const engine::render::cmd::RenderCommandBuffer> commands_,
            ref<Target> target_
        ) override;

    public:
        class VkState {
        public:
            using this_type = VkState;

        public:
            VkState(mref<VkScopedCmdMgr> cmd_) noexcept :
                cmd(std::move(cmd_)) {}

            VkState(mref<VkScopedCmdMgr> cmd_, mref<VkScopedResourceTable> srt_) noexcept :
                cmd(std::move(cmd_)),
                srt(std::move(srt_)) {}

            ~VkState() noexcept = default;

        public:
            VkScopedCmdMgr cmd;
            VkScopedResourceTable srt;
        };

    private:
        void translate(ref<VkState> state_, const engine::render::cmd::BeginRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BeginAccelerationPassRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BeginSubPassRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::NextSubpassRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::EndSubPassRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::EndAccelerationPassRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::EndRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindPipelineRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindResourceTableRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindIndexBufferRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindVertexBufferRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindSkeletalMeshRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindStaticMeshRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindStorageBufferRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindTextureRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindTextureSamplerRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindUniformBufferRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::DrawMeshRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::DrawSkeletalMeshRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::DrawDispatchRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::DrawDispatchIndirectRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::DispatchRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::DispatchIndirectRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BeginRenderingRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::EndRenderingRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BarrierRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::LambdaRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::AttachResourceRCmd& cmd_);
    };

    /** Destination of the virtual `record`; `tables` receives the table that must outlive the GPU execution of `cmd`. */
    struct VkTarget :
        public engine::render::cmd::RenderCommandTranslator::Target {
        ref<engine::accel::AccelCommandBuffer> cmd;
        VkResourceTable tables {};

        explicit VkTarget(ref<engine::accel::AccelCommandBuffer> cmd_) noexcept :
            cmd(cmd_) {}
    };
}
