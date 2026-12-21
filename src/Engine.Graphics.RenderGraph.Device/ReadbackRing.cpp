#include "ReadbackRing.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Graphics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	[[nodiscard]] u32 mipExtent(const u32 extent_, const u32 mip_) noexcept;

	[[nodiscard]] bool tryAllocate(
		ref<engine::graphics::Buffer> buffer_,
		ref<const sptr<engine::graphics::Device>> device_,
		const engine::graphics::MemoryProperties props_
	);

	template <typename Slots_>
	void destroySlots(ref<Slots_> slots_);
}

u64 hg::engine::render::graph::readbackBytes(
	ref<const ResourceDesc> source_,
	ref<const ResourceView> view_,
	ref<const TargetExtent> target_,
	ref<const SceneCounts> counts_
) {
	if (const auto* buffer = std::get_if<BufferDesc>(&source_)) {
		return resolve(buffer->size, countOf(counts_, buffer->size, target_));
	}

	const auto* image = std::get_if<ImageDesc>(&source_);
	::hg::assertrt(image != nullptr);

	const auto extent = resolve(image->extent, target_);
	const auto mip = view_.mips.first;
	const auto width = mipExtent(extent.x, mip);
	const auto height = mipExtent(extent.y, mip);

	const auto aspects = aspectsOf(image->format, view_);
	auto texel = 0uLL;
	if (aspects & vk::ImageAspectFlagBits::eDepth) {
		texel = image->format == vk::Format::eD16Unorm || image->format == vk::Format::eD16UnormS8Uint ? 2uLL : 4uLL;
	} else if (aspects & vk::ImageAspectFlagBits::eStencil) {
		texel = 1uLL;
	} else {
		const auto size = graphics::formatDataSize(graphics::api::vkTranslateFormat(image->format));
		::hg::assertrt(size > 0);
		texel = static_cast<u64>(size);
	}

	return alignUp(static_cast<u64>(width) * height * texel, 4uLL);
}

ReadbackRing::ReadbackRing(const sptr<graphics::Device> device_, mref<String> name_, const u64 bytes_, const u32 depth_) :
	_device(device_),
	_name(std::move(name_)),
	_bytes(bytes_) {

	const auto size = std::max(_bytes, 1uLL);
	_slots.resize(depth_);
	try {
		createSlots(size);
	} catch (...) {
		destroySlots(_slots);
		throw;
	}
}

ReadbackRing::~ReadbackRing() {
	destroySlots(_slots);
}

Opt<u32> ReadbackRing::claim(const u64 frame_) {
	concurrent::SpinLock guard { _lock };
	for (auto i = 0uz; i < _slots.size(); ++i) {
		if (not _slots[i].claimed) {
			_slots[i].claimed = true;
			_slots[i].frame = frame_;
			return static_cast<u32>(i);
		}
	}
	return None;
}

void ReadbackRing::release(const u32 slot_) {
	concurrent::SpinLock guard { _lock };
	::hg::assertrt(slot_ < _slots.size() && _slots[slot_].claimed);
	_slots[slot_].claimed = false;
}

std::span<const std::byte> ReadbackRing::read(const u32 slot_) const {
	::hg::assertrt(slot_ < _slots.size());
	const auto& buffer = _slots[slot_].buffer;
	return { static_cast<ptr<const std::byte>>(buffer.memory->mapping), static_cast<std::size_t>(_bytes) };
}

DeviceResource ReadbackRing::resource(const u32 slot_) const {
	::hg::assertrt(slot_ < _slots.size());
	return DeviceResource { {}, vk::Buffer { _slots[slot_].buffer.buffer }, nullptr, std::max(_bytes, 1uLL) };
}

u64 ReadbackRing::frame(const u32 slot_) const {
	::hg::assertrt(slot_ < _slots.size());
	return _slots[slot_].frame;
}

StringView ReadbackRing::name() const noexcept { return _name; }

u64 ReadbackRing::bytes() const noexcept { return _bytes; }

u32 ReadbackRing::depth() const noexcept { return static_cast<u32>(_slots.size()); }

void ReadbackRing::createSlots(const u64 size_) {
	for (auto& slot : _slots) {
		auto& buffer = slot.buffer;
		const auto usage = vk::BufferUsageFlags { vk::BufferUsageFlagBits::eTransferDst };
		buffer.device = _device->vkDevice();
		buffer.size = size_;
		buffer.usageFlags = usage;
		buffer.buffer = _device->vkDevice().createBuffer({ {}, size_, usage, vk::SharingMode::eExclusive });

		// shortcut: coherent memory only, add non-coherent cached memory with an aligned invalidate if a measurement asks for it.
		const auto coherent = graphics::MemoryProperty::eHostVisible | graphics::MemoryProperty::eHostCoherent;
		if (not tryAllocate(buffer, _device, coherent | graphics::MemoryProperty::eHostCached) &&
			not tryAllocate(buffer, _device, coherent)) {
			::hg::panic("readback ring: no HOST_VISIBLE | HOST_COHERENT memory type");
		}

		buffer.bind();
		buffer.map(size_);
	}
}

ReadbackCopyBody::ReadbackCopyBody(const ResourceView source_, const ResourceHandle target_, const bool image_, const u64 bytes_) :
	_source(source_),
	_target(target_),
	_image(image_),
	_bytes(bytes_) {}

void ReadbackCopyBody::record(ref<PassContext> context_) {
	if (_image) {
		const auto extent = context_.extent(_source.handle);
		const auto mip = _source.mips.first;
		context_.commands().copy(_source, _target, mipExtent(extent.x, mip), mipExtent(extent.y, mip), 1u);
	} else {
		context_.commands().copyBuffer(_source.handle, _target, _bytes);
	}
}

/**/

namespace {
	u32 mipExtent(const u32 extent_, const u32 mip_) noexcept {
		return std::max(extent_ >> mip_, 1u);
	}

	bool tryAllocate(
		ref<engine::graphics::Buffer> buffer_,
		ref<const sptr<engine::graphics::Device>> device_,
		const engine::graphics::MemoryProperties props_
	) {
		const auto requirements = device_->vkDevice().getBufferMemoryRequirements(buffer_.buffer);
		const auto flags = engine::graphics::api::vkTranslateMemoryProperties(props_);
		if (not engine::graphics::find_memory_type(device_->vkPhysicalDevice(), requirements.memoryTypeBits, flags).has_value()) {
			return false;
		}

		const auto result = engine::graphics::memory::allocate(
			*device_->allocator(),
			device_,
			vk::Buffer { buffer_.buffer },
			props_,
			buffer_.memory
		);
		// The renderer's ring build retries next frame on a throw (the readback is skipped meanwhile).
		if (result != engine::graphics::memory::AllocationResult::eSuccess) {
			throw std::runtime_error("readback ring: slot allocation failed (out of memory).");
		}
		return true;
	}

	template <typename Slots_>
	void destroySlots(ref<Slots_> slots_) {
		for (auto& slot : slots_) {
			if (slot.buffer.memory && slot.buffer.memory->mapping) {
				slot.buffer.unmap();
			}
			slot.buffer.destroy();
		}
	}
}
