#pragma once

#include "Memory/RenderMemory.hpp"
#include "RenderCommandAllocatorBase.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::cmd {
    class RenderCommandAllocator :
        public RenderCommandAllocatorBase {
    public:
        using this_type = RenderCommandAllocator;

        using memory_type = std::pmr::memory_resource;

        constexpr static size_type initial_memory_size = 1024uLL;

    protected:
        RenderCommandAllocator() noexcept;

        explicit RenderCommandAllocator(ref<render::RecordingBump> bump_) noexcept;

    protected:
        RenderCommandAllocator(mref<this_type> other_) noexcept;

    public:
        ~RenderCommandAllocator() noexcept override;

    public:
        ref<this_type> operator=(mref<this_type>) = delete;

        ref<this_type> operator=(cref<this_type>) = delete;

    protected:
        InlineAutoArray<uptr<memory_type>> _memory;
        ptr<render::RecordingBump> _bump = nullptr;

    public:
        void release();

    public:
        [[nodiscard]] void* allocateUnique(const size_type size_) final;

        [[nodiscard]] bool deallocateUnique(mref<void*> memory_) override;
    };
}
