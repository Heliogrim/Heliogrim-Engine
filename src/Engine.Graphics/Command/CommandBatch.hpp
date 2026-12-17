#pragma once

#include "CommandBuffer.hpp"
#include "../vkinc.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
    class CommandBatch {
    public:
        using this_type = CommandBatch;

    public:
        CommandBatch() = default;

        CommandBatch(mref<CommandBuffer> buffer_);

        CommandBatch(mref<Vector<CommandBuffer>> buffers_);

        CommandBatch(cref<this_type>) = delete;

        ~CommandBatch() noexcept = default;

        /**
         * Check whether this is empty
         *
         * @details Will check for no buffers and signals. Barriers without payload should not cause any (side-)effect.
         *
         * @returns True if no buffers and signals are present, otherwise false.
         */
        [[nodiscard]] bool empty() const noexcept;

        void reset();

    private:
        Vector<CommandBuffer> _buffers;

    public:
        [[nodiscard]] const Vector<CommandBuffer>& buffers() const noexcept;

        void push(CommandBuffer&& buffer_);

    private:
        /**
         * Barriers ( Fence, Signal )
         */
        Vector<vk::Semaphore> _barriers;

    public:
        [[nodiscard]] const Vector<vk::Semaphore>& barriers() const noexcept;

    private:
        Vector<vk::PipelineStageFlags> _barrierStages;

    public:
        [[nodiscard]] const Vector<vk::PipelineStageFlags>& barrierStages() const noexcept;

    public:
        void pushBarrier(const vk::Semaphore& barrier_, cref<vk::PipelineStageFlags> stage_);

    private:
        /**
         * Signals ( Fence, Signal )
         */
        Vector<vk::Semaphore> _signals;

    public:
        [[nodiscard]] const Vector<vk::Semaphore>& signals() const noexcept;

        void pushSignal(const vk::Semaphore& signal_);
    };
}
