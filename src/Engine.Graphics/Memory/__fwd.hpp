#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics::memory {
    struct AllocatedMemory;
    struct MemoryLayout;

    class MemoryCache;
    class MemoryPool;

    class Allocator;
    class VkAllocator;

    class GlobalPooledAllocator;
    class LocalPooledAllocator;

    enum AllocationResult : u8;
}
