#include "UiInputs.hpp"

#include "../Shape/TextureViewOf.hpp"

#include <cstring>

#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.Scene;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Render.Scene;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

namespace {
	/** The draw runs of one capture: a new run starts where the scissor or the image changes; indices shift by `indexBase_`. */
	void appendRuns(
		ref<reflow::CaptureData> capture_,
		ref<const reflow::ReflowCommandBuffer> records_,
		const u32 indexBase_,
		ref<Vector<UiDraw>> draws_
	);

	[[nodiscard]] std::span<const std::byte> bytesOf(const auto& range_);
}

/** A 1x1 white image in shader-read layout, the view untextured draws sample; replaces the legacy `ensureDefaultImage` asset. */
struct ReflowCapture::WhiteImage {
	explicit WhiteImage(ref<const sptr<graphics::Device>> device_) :
		device(device_),
		blocks(device_),
		sizes(device_, [](StringView) { return 0uLL; }) {
		target = TargetExtent { .extent = math::uivec3 { 1uL, 1uL, 1uL } };
		const auto desc = ResourceDesc {
			ImageDesc {
				.format = vk::Format::eR8G8B8A8Unorm,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { 1uL, 1uL, 1uL }, .scale = 1.F },
				.layers = 1,
				.mips = 1,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = None,
				.cube = false
			}
		};
		const auto need = sizes.of(desc, target);
		block = blocks.allocate(need.size, need.alignment, need.memoryTypeBits);
		if (not block.has_value()) {
			throw std::runtime_error("The reflow capture could not allocate its default image.");
		}

		auto pool = graphics::CommandPool { device->graphicsQueue() };
		try {
			resource = sizes.create(desc, target);
			device->vkDevice().bindImageMemory(resource.image, block->memory, block->offset);
			views = make_uptr<ViewCache>(device, resource.image, std::get<ImageDesc>(desc), target);

			pool.setup();
			auto cmd = pool.make();
			cmd.begin();
			const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
			const auto transition = [&](
				const vk::ImageLayout from_,
				const vk::ImageLayout to_,
				const vk::AccessFlags2 srcAccess_,
				const vk::AccessFlags2 dstAccess_
			) {
				const auto barrier = vk::ImageMemoryBarrier2 {
					vk::PipelineStageFlagBits2::eAllCommands, srcAccess_, vk::PipelineStageFlagBits2::eAllCommands, dstAccess_,
					from_, to_, vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, resource.image, range
				};
				cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, 0uL, nullptr, 0uL, nullptr, 1uL, &barrier });
			};
			transition(vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal, {}, vk::AccessFlagBits2::eTransferWrite);
			const auto white = vk::ClearColorValue { std::array { 1.F, 1.F, 1.F, 1.F } };
			cmd.vkCommandBuffer().clearColorImage(resource.image, vk::ImageLayout::eTransferDstOptimal, &white, 1uL, &range);
			transition(
				vk::ImageLayout::eTransferDstOptimal,
				vk::ImageLayout::eShaderReadOnlyOptimal,
				vk::AccessFlagBits2::eTransferWrite,
				vk::AccessFlagBits2::eShaderRead
			);
			cmd.end();
			cmd.submitWait();
			cmd.release();
			pool.destroy();

			view = std::bit_cast<u64>(
				views->get(ResourceView { ResourceHandle {}, Range { 0uL, 1uL }, Range { 0uL, 1uL }, vk::ImageAspectFlagBits::eColor })
			);
		} catch (...) {
			// the destructor never runs for a throwing constructor, so release the pool, block and image here
			pool.destroy();
			views.reset();
			if (resource.image) {
				sizes.destroy(resource);
			}

			blocks.free(*block);
			throw;
		}
	}

	WhiteImage(ref<const WhiteImage>) = delete;

	~WhiteImage() {
		device->vkDevice().waitIdle();
		views.reset();
		sizes.destroy(resource);
		blocks.free(*block);
	}

	sptr<graphics::Device> device;
	DeviceBlockSource blocks;
	DeviceSizeQuery sizes;
	TargetExtent target {};
	Opt<DeviceBlock> block {};
	DeviceResource resource {};
	uptr<ViewCache> views {};
	u64 view = 0uLL;
};

ReflowCapture::ReflowCapture(sptr<graphics::Device> device_) :
	_device(std::move(device_)),
	_white(make_uptr<WhiteImage>(_device)),
	_dedicated(make_uptr<graphics::memory::VkAllocator>(_device)) {}

ReflowCapture::~ReflowCapture() {
	_device->vkDevice().waitIdle();
	for (auto& ring : _rings | std::views::values) {
		destroyRing(*ring);
	}
}

void ReflowCapture::release(const u64 targetKey_) {
	const auto it = _rings.find(targetKey_);
	if (it == _rings.end()) {
		return;
	}

	destroyRing(*it->second);
	_rings.erase(it);
}

size_t ReflowCapture::rings() const noexcept {
	return _rings.size();
}

void ReflowCapture::destroyRing(ref<Ring> ring_) {
	for (auto* const uploads : { &ring_.vertices, &ring_.indices }) {
		for (auto& entry : *uploads) {
			for (auto* const buffer : { &entry.buffer, &entry.retired }) {
				if (buffer->buffer == nullptr) {
					continue;
				}

				buffer->destroy();
			}
		}
	}
}

u64 ReflowCapture::defaultImage() const noexcept {
	return _white->view;
}

void ReflowCapture::fill(const u64 targetKey_, ref<const graphics::scene::SceneView> view_, ref<UiInputs> inputs_, ref<FrameSync> sync_) {
	auto model = ptr<const reflow::UISceneModel> { nullptr };
	if (const auto system = view_.getRenderSceneSystem(); system != nullptr) {
		system->getRegistry().forEach<reflow::UISceneModel>(
			[&model](const auto& model_) {
				model = std::addressof(model_);
			}
		);
	}

	inputs_.opaque.clear();
	inputs_.alpha.clear();
	if (model == nullptr) {
		return;
	}

	auto& window = model->getWindow();
	const auto& layout = window.getLayoutState();
	if (layout.layoutSize.anyZero()) {
		return;
	}

	auto records = reflow::ReflowCommandBuffer {};
	const auto scissor = math::Extent2f32 {
		std::ceilf(layout.layoutSize.x), std::ceilf(layout.layoutSize.y), std::floorf(layout.layoutOffset.x),
		std::floorf(layout.layoutOffset.y)
	};
	records.pushScissor(scissor);
	window.render(&records);
	// like the legacy pass: popping the window scissor closes its span
	[[maybe_unused]] const auto popped = records.popScissor();
	fill(targetKey_, records, inputs_, sync_);
}

void ReflowCapture::fill(const u64 targetKey_, ref<reflow::ReflowCommandBuffer> records_, ref<UiInputs> inputs_, ref<FrameSync> sync_) {
	inputs_.opaque.clear();
	inputs_.alpha.clear();

	if (not records_._imageWait.empty()) {
		/* `waitStages` is parallel to `waits` once anything sets it */
		sync_.waitStages.resize(sync_.waits.size(), vk::PipelineStageFlagBits2::eColorAttachmentOutput);
		for (const auto semaphore : records_._imageWait) {
			sync_.waits.push_back(semaphore);
			sync_.waitStages.push_back(vk::PipelineStageFlagBits2::eFragmentShader);
		}
	}

	for (const auto semaphore : records_._imageSignal) {
		sync_.signals.push_back(semaphore);
	}

	auto& opaque = records_._opaque;
	auto& alpha = records_._alpha;
	if (opaque.vertices.empty() && alpha.vertices.empty()) {
		return;
	}

	const auto vertexBase = static_cast<u32>(opaque.vertices.size());
	auto rebased = Vector<u32> {
		std::from_range, alpha.indices | std::views::transform([vertexBase](const u32 index_) { return index_ + vertexBase; })
	};

	/* one ring per target, so targets in flight together never share a slot */
	auto& owned = _rings[targetKey_];
	if (owned == nullptr) {
		owned = make_uptr<Ring>();
	}

	/* heap rings, so the stored vertex and index views survive a rehash on another target's insert */
	auto& ring = *owned;
	const auto slot = ring.next;
	ring.next = (ring.next + 1uL) % static_cast<u32>(ring.vertices.size());
	upload(ring.vertices[slot], bytesOf(opaque.vertices), bytesOf(alpha.vertices), vk::BufferUsageFlagBits::eVertexBuffer);
	upload(ring.indices[slot], bytesOf(opaque.indices), bytesOf(rebased), vk::BufferUsageFlagBits::eIndexBuffer);

	auto& vertices = ring.vertices[slot];
	vertices.vertexView = graphics::VertexBufferView {
		.stride = sizeof(graphics::uivertex),
		.size = static_cast<s64>((opaque.vertices.size() + alpha.vertices.size()) * sizeof(graphics::uivertex)),
		.offset = 0z,
		.buffer = vertices.buffer.buffer
	};
	auto& indices = ring.indices[slot];
	indices.indexView = graphics::IndexBufferView {
		.vertexIndexType = graphics::VertexIndexType::eU32,
		.size = static_cast<s64>((opaque.indices.size() + rebased.size()) * sizeof(u32)),
		.offset = 0z,
		.buffer = indices.buffer.buffer
	};
	inputs_.vertices = &vertices.vertexView;
	inputs_.indices = &indices.indexView;

	appendRuns(opaque, records_, 0uL, inputs_.opaque);
	appendRuns(alpha, records_, static_cast<u32>(opaque.indices.size()), inputs_.alpha);
}

void ReflowCapture::upload(
	ref<Upload> into_,
	const std::span<const std::byte> first_,
	const std::span<const std::byte> second_,
	const vk::BufferUsageFlags usage_
) {
	const auto size = static_cast<u64>(first_.size() + second_.size());
	/* this slot's last frame has retired, so the buffer a growth replaced back then can go */
	if (into_.retired.buffer != nullptr) {
		into_.retired.destroy();
		into_.retired = graphics::Buffer {};
	}

	auto& buffer = into_.buffer;
	if (buffer.buffer == nullptr || buffer.size < size) {
		if (buffer.buffer != nullptr) {
			into_.retired = std::exchange(buffer, graphics::Buffer {});
		}

		/* grow by half so a slowly growing UI does not reallocate every frame */
		const auto capacity = (std::max)(size + size / 2uLL, 64uLL * 1024uLL);
		// shortcut: one vkAllocateMemory per ring buffer counts against maxMemoryAllocationCount, fine at editor scale; suballocate from one mapped block when windows grow
		buffer.device = _device->vkDevice();
		buffer.size = capacity;
		buffer.usageFlags = usage_;
		buffer.buffer = _device->vkDevice().createBuffer({ {}, capacity, usage_, vk::SharingMode::eExclusive });
		const auto req = _device->vkDevice().getBufferMemoryRequirements(buffer.buffer);
		const auto result = _dedicated->allocate(
			graphics::memory::MemoryLayout {
				req.alignment,
				graphics::MemoryProperty::eHostVisible | graphics::MemoryProperty::eHostCoherent,
				req.memoryTypeBits
			},
			req.size,
			buffer.memory
		);
		if (result != graphics::memory::AllocationResult::eSuccess) {
			buffer.destroy();
			buffer = graphics::Buffer {};
			throw std::runtime_error("The reflow capture could not allocate its upload buffer.");
		}

		buffer.bind();
		/* mapped for the buffer's life; destroy() unmaps before it frees */
		buffer.map(VK_WHOLE_SIZE);
	}

	if (size == 0uLL) {
		return;
	}

	auto* const mapping = static_cast<ptr<std::byte>>(buffer.memory->mapping);
	std::memcpy(mapping, first_.data(), first_.size());
	std::memcpy(mapping + first_.size(), second_.data(), second_.size());
}

/**/

namespace {
	/** The draw runs of one capture: a new run starts where the scissor or the image changes; indices shift by `indexBase_`. */
	void appendRuns(
		ref<reflow::CaptureData> capture_,
		ref<const reflow::ReflowCommandBuffer> records_,
		const u32 indexBase_,
		ref<Vector<UiDraw>> draws_
	) {
		if (records_._scissors.empty() || capture_.scissorSpan.empty()) {
			return;
		}

		const auto end = capture_.scissorSpan.back().last;
		/* a closing image span keeps the walk inside the image spans */
		if (capture_.imageSpan.empty() || capture_.imageSpan.back().last != end) {
			capture_.imageSpan.emplace_back(end, end, ~0uL);
		}

		auto scissorIt = capture_.scissorSpan.begin();
		auto imageIt = capture_.imageSpan.begin();
		auto idx = capture_.scissorSpan.front().first;
		while (idx < end) {
			const auto next = (std::min)(
				idx < scissorIt->first ? scissorIt->first : scissorIt->last,
				idx < imageIt->first ? imageIt->first : imageIt->last
			);
			const auto& scissor = records_._scissors[scissorIt->idx];
			/* VUID-vkCmdSetScissor-x-00595: clip a negative offset into the extent */
			const auto x = static_cast<s32>(scissor.offsetX);
			const auto y = static_cast<s32>(scissor.offsetY);
			const auto width = std::max(static_cast<s32>(scissor.width) + std::min(x, 0), 0);
			const auto height = std::max(static_cast<s32>(scissor.height) + std::min(y, 0), 0);
			const auto inImage = idx >= imageIt->first && idx < imageIt->last;
			draws_.push_back(
				UiDraw {
					.firstIndex = indexBase_ + idx,
					.indexCount = next - idx,
					.scissor = vk::Rect2D {
						vk::Offset2D { std::max(x, 0), std::max(y, 0) },
						vk::Extent2D { static_cast<u32>(width), static_cast<u32>(height) }
					},
					.imageView = inImage ? viewOf(records_._images[imageIt->idx]) : 0uLL
				}
			);

			if (scissorIt->last == next) {
				++scissorIt;
			}

			if (imageIt->last == next) {
				++imageIt;
			}

			idx = next;
		}
	}

	[[nodiscard]] std::span<const std::byte> bytesOf(const auto& range_) {
		return std::as_bytes(std::span { range_ });
	}
}
