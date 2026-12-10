#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
import Engine.Common;
import Engine.Memory;
#endif

namespace hg::engine::render {
	struct Domain {
		constexpr static auto tag = engine::memory::Tag::eRender;
	};

	using FrameArena = engine::memory::Arena<Domain>;
	using RecordingBump = engine::memory::Bump<Domain>;

	class RenderAllocator {
	public:
		explicit RenderAllocator(ref<const engine::memory::RetentionSettings> settings_ = {});

	public:
		RenderAllocator(ref<const RenderAllocator>) = delete;

		RenderAllocator(mref<RenderAllocator>) = delete;

	public:
		~RenderAllocator();

	public:
		ref<RenderAllocator> operator=(ref<const RenderAllocator>) = delete;

		ref<RenderAllocator> operator=(mref<RenderAllocator>) = delete;

	private:
		engine::memory::PagePool _pool;
		concurrent::SpinMutex _mtx;
		DenseMap<u32, uptr<FrameArena>> _frames;
		FrameArena _domain;

	public:
		[[nodiscard]] ref<FrameArena> frame(const u32 slot_);

		void release(const u32 slot_) noexcept;

		/**
		 * Domain lifetime: lives until the allocator dies.
		 */
		[[nodiscard]] ptr<void> allocate(const std::size_t size_, const std::size_t align_);

		void deallocate(ptr<void> mem_, const std::size_t size_, const std::size_t align_) noexcept;

		[[nodiscard]] ref<engine::memory::PagePool> pool() noexcept;

		void endFrame() noexcept;
	};

	static_assert(engine::memory::IsAllocator<RenderAllocator>);
}
