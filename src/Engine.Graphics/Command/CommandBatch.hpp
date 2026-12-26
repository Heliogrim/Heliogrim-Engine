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
        /**
         * Default constructor
         */
        CommandBatch() = default;

        /**
         * Constructor
         *
         * @param  buffer_ The buffer.
         */
        CommandBatch(mref<CommandBuffer> buffer_);

        CommandBatch(mref<Vector<CommandBuffer>> buffers_);

        CommandBatch(cref<this_type>) = delete;

        /**
         * Destructor
         */
        ~CommandBatch() noexcept = default;

        /**
         * Check whether this is empty
         *
         * @details Will check for no buffers and signals. Barriers without payload should not cause any (side-)effect.
         *
         * @returns True if no buffers and signals are present, otherwise false.
         */
        [[nodiscard]] bool empty() const noexcept;

        /**
         * Resets this
         */
        void reset();

    private:
        /**
         * Buffers
         */
        Vector<CommandBuffer> _buffers;

    public:
        /**
         * Gets the buffers
         *
         * @returns A list of.
         */
        [[nodiscard]] const Vector<CommandBuffer>& buffers() const noexcept;

        /**
         * Pushes an object onto this fifo
         *
         * @param [in,out] buffer_ The buffer to push.
         */
        void push(CommandBuffer&& buffer_);

    private:
        /**
         * Barriers ( Fence, Signal )
         */
        Vector<vk::Semaphore> _barriers;

    public:
        /**
         * Gets the barriers
         *
         * @returns A list of.
         */
        [[nodiscard]] const Vector<vk::Semaphore>& barriers() const noexcept;

    private:
        /**
         * Barrier Stages
         */
        Vector<vk::PipelineStageFlags> _barrierStages;

    public:
        /**
         * Barrier stages
         *
         * @returns A const reference to the Collection of vk::PipelineStageFlags.
         */
        [[nodiscard]] const Vector<vk::PipelineStageFlags>& barrierStages() const noexcept;

    public:
        /**
         * Pushes a barrier
         *
         * @param  barrier_ The semaphore.
         * @param  stage_ The barrier stage.
         */
        void pushBarrier(const vk::Semaphore& barrier_, cref<vk::PipelineStageFlags> stage_);

    private:
        /**
         * Signals ( Fence, Signal )
         */
        Vector<vk::Semaphore> _signals;

    public:
        /**
         * Gets the signals
         *
         * @returns A list of.
         */
        [[nodiscard]] const Vector<vk::Semaphore>& signals() const noexcept;

        /**
         * Pushes a signal
         *
         * @param  signal_ The signal.
         */
        void pushSignal(const vk::Semaphore& signal_);
    };
}
