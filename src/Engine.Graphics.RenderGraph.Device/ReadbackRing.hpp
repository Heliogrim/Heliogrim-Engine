#pragma once

#include "DeviceSizeQuery.hpp"
#include "PassBody.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	/**
	 * Bytes a readback slot holds: a buffer's resolved size, or one layer of the view's first mip at the aspect the copy takes
	 * (the lowest: depth for a depth/stencil format, 4 bytes per texel for D32 and D24; stencil alone 1), tightly packed, rounded up to 4.
	 * assertrt: the format maps to a texel size.
	 */
	[[nodiscard]] u64 readbackBytes(
		ref<const ResourceDesc> source_,
		ref<const ResourceView> view_,
		ref<const TargetExtent> target_,
		ref<const SceneCounts> counts_
	);

	/** `depth_` host-visible, host-coherent buffers of `bytes_` each, preferring cached memory. Owns the readback's name. */
	class ReadbackRing {
	public:
		ReadbackRing(const sptr<graphics::Device> device_, mref<String> name_, const u64 bytes_, const u32 depth_);

		ReadbackRing(ref<const ReadbackRing>) = delete;

		/** No GPU copy into a slot may be pending: the renderer drops rings through the retire queue. */
		~ReadbackRing();

	private:
		struct Slot {
			bool claimed = false;
			u64 frame = 0uLL;
			graphics::Buffer buffer;
		};

	private:
		sptr<graphics::Device> _device;
		String _name;
		u64 _bytes;
		concurrent::SpinMutex _lock;
		Vector<Slot> _slots;

	private:
		/** Builds every slot's buffer; the ctor releases the partial result when this throws. */
		void createSlots(const u64 size_);

	public:
		/** A free slot, now claimed for `frame_`; None when every slot is claimed (QL4: the copy is skipped). */
		[[nodiscard]] Opt<u32> claim(const u64 frame_);

		/** Returns a claimed slot; the caller has awaited the frame's value or the frame failed. assertrt: the slot is claimed. */
		void release(const u32 slot_);

		/** The slot's bytes (coherent memory: no invalidate). Valid until `release`. */
		[[nodiscard]] std::span<const std::byte> read(const u32 slot_) const;

		[[nodiscard]] DeviceResource resource(const u32 slot_) const;

		/** The frame the slot was claimed for. Valid until `release`; a claimed slot's state is only written by its holder, so no lock. */
		[[nodiscard]] u64 frame(const u32 slot_) const;

		[[nodiscard]] StringView name() const noexcept;

		[[nodiscard]] u64 bytes() const noexcept;

		[[nodiscard]] u32 depth() const noexcept;
	};

	/** One readback a frame delivered; read after `value` is reached, then `ring->release(slot)`. `name` views `ring->name()`. */
	struct ReadbackResult {
		ReadbackHandle handle;
		StringView name;
		u64 value;
		u64 frame;
		u32 slot;
		sptr<ReadbackRing> ring;
	};

	/** Copies the readback source into the frame's ring slot through `RenderCommandBuffer` only (N1). */
	class ReadbackCopyBody final :
		public PassBody {
	public:
		ReadbackCopyBody(const ResourceView source_, const ResourceHandle target_, const bool image_, const u64 bytes_);

	private:
		ResourceView _source;
		ResourceHandle _target;
		bool _image;
		u64 _bytes;

	public:
		void record(ref<PassContext> context_) override;
	};
}
