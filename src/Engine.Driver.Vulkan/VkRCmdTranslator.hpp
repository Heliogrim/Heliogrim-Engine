#pragma once

#include "VkCmdMgr.hpp"
#include "VkDescriptorArena.hpp"
#include "VkGraphResolver.hpp"
#include "VkNativeBatch.hpp"
#include "VkResourceTable.hpp"
#include "VkScopedCmdMgr.hpp"
#include "VkScopedResourceTable.hpp"
#include "VkUploadArena.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Command;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.Types;
import std;
#endif

namespace hg::driver::vk {
    struct VkTarget;
    class VkDescriptorWriter;

    struct VkBufferRange {
        VkBuffer buffer;
        u64 offset;
        u64 size;
        engine::render::graph::ResourceHandle handle;
    };

    /** Raw VkImageView owned outside the graph (BindMaterialImageRCmd). */
    struct VkExternalImage {
        /** One view per array element, held by the command; a plain texture holds one. */
        std::span<const u64> natives;
    };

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

            using Binding = std::variant<
                engine::render::graph::ResourceView,
                VkBufferRange,
                engine::graphics::SamplerDesc,
                VkUploadSlice,
                VkExternalImage
            >;

        public:
            VkState(mref<VkScopedCmdMgr> cmd_) noexcept :
                cmd(std::move(cmd_)) {}

            VkState(mref<VkScopedCmdMgr> cmd_, mref<VkScopedResourceTable> srt_) noexcept :
                cmd(std::move(cmd_)),
                srt(std::move(srt_)) {}

            ~VkState() noexcept = default;

        public:
            using BindingList = Vector<std::pair<StringView, Binding>>;

            VkScopedCmdMgr cmd;
            VkScopedResourceTable srt;

            /* v2 `record` only: set by `record`, which rejects the legacy srt commands (they throw when `v2` is set) */
            ptr<VkTarget> v2 = nullptr;
            nmpt<const engine::accel::AccelerationPipeline> pipeline = nullptr;
            bool dirty = true;
            /* the bindless set is bound at set 0 under a compatible layout in this record, per bind point (graphics, compute) */
            std::array<bool, 2uz> setZero {};

            /* keyed by the interface id; the bind commands own the views until `record` returns */
            BindingList bindings;

            [[nodiscard]] ptr<Binding> find(const StringView id_) noexcept {
                for (auto& entry : bindings) {
                    if (entry.first == id_) {
                        return std::addressof(entry.second);
                    }
                }
                return nullptr;
            }

            /** `id_` is stored as a view, not copied: its characters must outlive `record`. */
            void bind(const StringView id_, mref<Binding> binding_) {
                if (const auto found = find(id_)) {
                    *found = std::move(binding_);
                } else {
                    bindings.emplace_back(id_, std::move(binding_));
                }
                dirty = true;
            }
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

        void translate(ref<VkState> state_, const engine::render::cmd::BindPipelineRefRCmd& cmd_);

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

        void translate(ref<VkState> state_, const engine::render::cmd::DrawIndexedIndirectCountRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::DispatchRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::DispatchIndirectRCmd& cmd_);

        /** Sets viewport and scissor from the area; pipelines used under it must declare both dynamic (VkPipelineCompiler does). */
        void translate(ref<VkState> state_, const engine::render::cmd::BeginRenderingRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::EndRenderingRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BarrierRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::LambdaRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::AttachResourceRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindImageRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindMaterialImageRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindBufferRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindSamplerRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BindUniformDataRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::PushConstantsRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::CopyRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::CopyBufferRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::FillBufferRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::UploadBufferRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::ResetTimestampsRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::WriteTimestampRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::BlitRCmd& cmd_);

        void translate(ref<VkState> state_, const engine::render::cmd::ScissorRCmd& cmd_);

        /** Allocates, writes and binds the descriptor sets of the bound pipeline when a binding changed. */
        void flush(ref<VkState> state_);

        void bindPipeline(ref<VkState> state_, ptr<const engine::accel::AccelerationPipeline> pipeline_);
    };

    /** Destination of the virtual `record`; the arenas back the descriptor sets and upload slices until the GPU is done with `cmd`. */
    struct VkTarget :
        public engine::render::cmd::RenderCommandTranslator::Target {
        ref<engine::accel::AccelCommandBuffer> cmd;
        ref<const VkGraphResolver> resolver;
        ref<VkDescriptorArena> descriptors;
        ref<VkUploadArena> uploads;
        ref<engine::graphics::Device> device;
        /** Optional, for diagnostics only; non-owning. */
        StringView passName {};
        /** Null means a local writer, for callers outside the executor. */
        ptr<VkDescriptorWriter> writer = nullptr;
        /** Optional retained storage for the binding table of one `record`; null allocates per record. */
        ptr<VkRCmdTranslator::VkState::BindingList> bindings = nullptr;

        VkTarget(
            ref<engine::accel::AccelCommandBuffer> cmd_,
            ref<const VkGraphResolver> resolver_,
            ref<VkDescriptorArena> descriptors_,
            ref<VkUploadArena> uploads_,
            ref<engine::graphics::Device> device_
        ) noexcept :
            cmd(cmd_),
            resolver(resolver_),
            descriptors(descriptors_),
            uploads(uploads_),
            device(device_) {}
    };
}
