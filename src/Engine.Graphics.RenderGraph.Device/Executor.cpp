#include "Executor.hpp"

#include <Engine.Graphics/Debug/CommandLabelSink.hpp>
#include <Engine.Graphics/vkinc.hpp>

import Engine.Asserts;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

namespace {
	/** Passes recorded across all frames; sampled once per frame while a capture runs. */
	constinit obs::Counter<u64> passesRecorded { "Render.PassesRecorded" };

	/** Emits label begin/end as lambda commands; the translator runs them on the live Vulkan command buffer. */
	struct RenderLabelSink final :
		obs::LabelSink {
		ref<render::cmd::RenderCommandBuffer> commands;

		explicit RenderLabelSink(ref<render::cmd::RenderCommandBuffer> commands_) noexcept :
			commands(commands_) {}

		void beginLabel(ref<const obs::SpanSite> site_) noexcept override {
			commands.lambda(
				[site = &site_](ref<accel::AccelCommandBuffer> cmd_) {
					graphics::CommandLabelSink { cmd_ }.beginLabel(*site);
				}
			);
		}

		void endLabel() noexcept override {
			commands.lambda([](ref<accel::AccelCommandBuffer> cmd_) { graphics::CommandLabelSink { cmd_ }.endLabel(); });
		}
	};

	/** Resolves graph handles against the frame state, falling back to the external resolver (imports). */
	class GraphResolver final :
		public driver::vk::VkGraphResolver {
	public:
		using ExternalFn = std::function<Opt<DeviceResource>(ResourceHandle)>;

		GraphResolver(ref<const FrameState> state_, ptr<const ExternalFn> external_) noexcept :
			_state(state_),
			_external(external_) {}

	private:
		ref<const FrameState> _state;
		ptr<const ExternalFn> _external;

	private:
		[[nodiscard]] DeviceResource find(const ResourceHandle handle_) const {
			auto found = _state.resource(handle_);
			if (not found.has_value() && _external != nullptr && *_external) {
				found = (*_external)(handle_);
			}

			if (not found.has_value()) {
				throw std::runtime_error(std::format("Graph resource {} is not backed this frame.", handle_.index));
			}

			return *found;
		}

	public:
		[[nodiscard]] VkImage image(const ResourceHandle handle_) const override {
			const auto found = find(handle_);
			if (not found.image) {
				throw std::runtime_error(std::format("Graph resource {} is not an image.", handle_.index));
			}

			return static_cast<VkImage>(found.image);
		}

		[[nodiscard]] VkImageView view(ref<const ResourceView> view_) const override {
			const auto found = find(view_.handle);
			const auto view = found.views != nullptr ? found.views->get(view_) : vk::ImageView {};
			if (not view) {
				throw std::runtime_error(std::format("Graph resource {} has no image view.", view_.handle.index));
			}

			return static_cast<VkImageView>(view);
		}

		[[nodiscard]] vk::Format format(const ResourceHandle handle_) const override {
			const auto found = find(handle_);
			if (found.views == nullptr) {
				throw std::runtime_error(std::format("Graph resource {} has no image view.", handle_.index));
			}

			return found.views->format();
		}

		[[nodiscard]] vk::Extent3D extent(const ResourceHandle handle_) const override {
			const auto found = find(handle_);
			if (found.views == nullptr) {
				throw std::runtime_error(std::format("Graph resource {} has no image view.", handle_.index));
			}

			return found.views->extent();
		}

		[[nodiscard]] u64 bufferSize(const ResourceHandle handle_) const override {
			return find(handle_).size;
		}

		[[nodiscard]] VkBuffer buffer(const ResourceHandle handle_) const override {
			const auto found = find(handle_);
			if (not found.buffer) {
				throw std::runtime_error(std::format("Graph resource {} is not a buffer.", handle_.index));
			}

			return static_cast<VkBuffer>(found.buffer);
		}
	};

	[[nodiscard]] vk::ImageSubresourceRange rangeOf(ref<const ResourceView> view_) noexcept;

	using ImageBarriers = engine::memory::ArenaVector<vk::ImageMemoryBarrier2, render::RecordingBump>;
	using BufferBarriers = engine::memory::ArenaVector<vk::BufferMemoryBarrier2, render::RecordingBump>;

	/** Handles that resolve to nothing (not backed this frame) are skipped. */
	void convert(
		ref<const BarrierSet> set_,
		ref<const FrameState> state_,
		ref<const Executor::ResolveFn> external_,
		ref<ImageBarriers> images_,
		ref<BufferBarriers> buffers_
	);

	/** Keeps the capacity of the outer and every inner vector. */
	template <typename T>
	void resetNested(ref<Vector<Vector<T>>> into_, const size_t size_) {
		into_.resize(size_);
		for (auto& inner : into_) {
			inner.clear();
		}
	}

	void emit(ref<engine::render::cmd::RenderCommandBuffer> commands_, ref<const ImageBarriers> images_, ref<const BufferBarriers> buffers_);
}

Executor::Executor(
	sptr<graphics::Device> device_,
	ref<engine::Scheduler> scheduler_,
	ref<CommandPools> pools_,
	ptr<PersistentStore> store_,
	uptr<render::cmd::RenderCommandTranslator> translator_
) :
	_device(std::move(device_)),
	_scheduler(scheduler_),
	_pools(pools_),
	_store(store_),
	_translator(std::move(translator_)) {
	::hg::assertd(_translator != nullptr);
}

Executor::~Executor() {
	for (auto& [key, list] : _buffers) {
		for (auto& buffer : list->all) {
			buffer.release();
		}
	}
}

void Executor::recordInto(
	ref<const engine::render::cmd::RenderCommandBuffer> commands_,
	ref<engine::accel::AccelCommandBuffer> cmd_,
	const u32 slot_,
	const u64 thread_,
	ref<const driver::vk::VkGraphResolver> resolver_,
	const StringView passName_
) {
	ptr<BufferList> list; {
		concurrent::SpinLock guard { _lock };
		auto& entry = _buffers[std::make_pair(slot_, thread_)];
		if (entry == nullptr) {
			entry = make_uptr<BufferList>();
		}

		list = entry.get();
	}

	/* arenas are owned by the (slot, worker) list: only that worker touches them while recording */
	if (list->desc == nullptr) {
		list->desc = std::make_unique<driver::vk::VkDescriptorArena>(_device->vkDevice());
		list->upload = std::make_unique<driver::vk::VkUploadArena>(_device->vkPhysicalDevice(), _device->vkDevice());
	}

	auto target = driver::vk::VkTarget { cmd_, resolver_, *list->desc, *list->upload, *_device };
	target.passName = passName_;
	target.writer = &list->writer;
	target.bindings = &list->bindings;
	_translator->record(&commands_, target);
}

u64 Executor::execute(
	ref<const CompiledGraph> compiled_,
	ref<FrameState> state_,
	const u32 slot_,
	const std::span<const u32> selection_,
	const std::span<const ptr<PassBody>> bodies_,
	ref<driver::vk::VkTimeline> timeline_,
	const u64 frame_,
	const std::span<const ptr<const PersistentResource>> written_,
	ResolveFn external_,
	const std::span<const Backing> backings_,
	PassContext::ValidFn valid_,
	const std::span<const nmpt<const accel::AccelerationPipeline>> pipelines_,
	PassContext::RequestFn request_,
	ref<const FrameSync> sync_
) {
	/* watched outside the fiber fan-out; the pass bodies open their own scope on the fibers */
	auto watch = std::optional<scheduler::fiber::self::WatchScope> { std::in_place };
	const auto& passes = compiled_.passes();
	const auto& tables = compiled_.switchTables();
	const auto count = static_cast<u32>(passes.size());
	::hg::assertd(selection_.size() == tables.size());
	::hg::assertd(bodies_.size() == passes.size());
	::hg::assertd(pipelines_.empty() || pipelines_.size() == passes.size());

	ptr<SlotState> slot; {
		concurrent::SpinLock guard { _lock };
		auto& entry = _slots[slot_];
		if (entry == nullptr) {
			entry = make_uptr<SlotState>();
		}

		slot = entry.get();
	}

	if (slot->pending) {
		throw std::logic_error("Executor::execute on a slot that was not retired.");
	}

	auto& active = slot->active;
	active.assign(count, true);
	auto& before = slot->before;
	resetNested(before, count + 1uL);
	auto& after = slot->after;
	resetNested(after, count);

	// Tables are ordered outer before inner: reachable by containment, only deselected branches of reachable tables deactivate passes.
	auto& reachable = slot->reachable;
	reachable.assign(tables.size(), false);
	auto& children = slot->children;
	resetNested(children, tables.size());
	auto& roots = slot->roots;
	roots.clear();
	for (u32 s = 0uL; s < tables.size(); ++s) {
		const auto& table = tables[s];
		const auto picked = selection_[s];
		::hg::assertd(picked < table.branchPasses.size());
		::hg::assertd(picked < table.branchExit.size());
		if (picked >= table.branchPasses.size() || picked >= table.branchExit.size()) {
			continue;
		}

		if (table.parentTable.has_value()) {
			::hg::assertd(*table.parentTable < s);
			children[*table.parentTable].push_back(s);
			reachable[s] = reachable[*table.parentTable] && selection_[*table.parentTable] == table.parentBranch.value();
		} else {
			roots.push_back(s);
			reachable[s] = true;
		}

		if (not reachable[s]) {
			continue;
		}

		for (u32 b = 0uL; b < table.branchPasses.size(); ++b) {
			if (b == picked) {
				continue;
			}

			const auto& branch = table.branchPasses[b];
			for (u32 p = branch.first; p < branch.first + branch.count; ++p) {
				active[p] = false;
			}
		}
	}

	// One exit per reachable table, anchored to its span; children before their parent so an inner exit lands before the outer one.
	// A slot key orders the emit points in time: before[n] is 2n, after[p] is 2p + 1. A parent anchors no earlier than its latest child.
	const auto anchor = [&](const auto& self_, const u32 s_) -> s64 {
		auto latest = s64 { -1 };
		for (const auto child : children[s_]) {
			latest = std::max(latest, self_(self_, child));
		}

		if (not reachable[s_]) {
			return -1;
		}

		const auto& table = tables[s_];
		auto lo = table.branchPasses.front().first;
		auto hi = lo;
		auto any = false;
		for (const auto& branch : table.branchPasses) {
			if (branch.count != 0uL) {
				lo = any ? std::min(lo, branch.first) : branch.first;
				any = true;
			}
			hi = std::max(hi, branch.first + branch.count);
		}

		if (not any) {
			lo = hi;
		}

		const auto* exit = &table.branchExit[selection_[s_]];
		auto key = s64 { -1 };
		for (u32 p = hi; p-- > lo;) {
			if (active[p]) {
				key = 2 * static_cast<s64>(p) + 1;
				break;
			}
		}

		if (key < 0) {
			auto next = hi;
			while (next < count && not active[next]) {
				++next;
			}

			key = 2 * static_cast<s64>(next);
		}

		key = std::max(key, latest);
		if (key % 2 == 1) {
			after[key / 2].push_back(exit);
		} else {
			before[key / 2].push_back(exit);
		}
		return key;
	};
	for (const auto root : roots) {
		anchor(anchor, root);
	}

	/**/

	auto& order = slot->order;
	order.clear();
	for (u32 i = 0uL; i < count; ++i) {
		if (active[i]) {
			order.push_back(i);
		}
	}

	auto& buffers = slot->buffers;
	buffers.assign(order.size(), nullptr);
	const auto resolver = GraphResolver { state_, external_ ? std::addressof(external_) : nullptr };
	auto remaining = std::atomic<u32> { static_cast<u32>(order.size()) };
	auto done = scheduler::Signal {};

	const auto emitSet = [&](ref<render::RecordingBump> bump_, ref<render::cmd::RenderCommandBuffer> commands_, ref<const BarrierSet> set_) {
		auto images = ImageBarriers { engine::memory::alloc<vk::ImageMemoryBarrier2>(bump_) };
		auto buffers = BufferBarriers { engine::memory::alloc<vk::BufferMemoryBarrier2>(bump_) };
		convert(set_, state_, external_, images, buffers);
		emit(commands_, images, buffers);
	};

	::hg::assertd(compiled_.passStates().size() == passes.size());

	auto failure = std::exception_ptr {};
	/* shared by every pass of the frame; assigned into retained capacity */
	slot->specialisation.features = compiled_.graph().features;
	const auto& specialisation = slot->specialisation;
	slot->descs.resize(std::max<size_t>(slot->descs.size(), count));
	const auto recordPass = [&](const u32 at_) {
		const auto watched = scheduler::fiber::self::WatchScope {};
		const auto i = order[at_];

		passesRecorded.add(1uLL);
		auto bump = render::RecordingBump { _memory.frame(slot_) };
		auto commands = render::cmd::RenderCommandBuffer { bump };
		commands.begin();

		/* Labels ride the command stream so they sit inside the Vulkan begin/end window; no sink without debug utils. */
		auto labels = RenderLabelSink { commands };
		auto span = std::optional<obs::LabeledSpan> {};
		span.emplace(*compiled_.passSites()[i], _device->application().debugUtils() ? static_cast<ptr<obs::LabelSink>>(&labels) : nullptr);

		/* one barrier per set: two layout transitions of one subresource in one barrier have no defined order */
		for (const auto set : before[i]) {
			emitSet(bump, commands, *set);
		}

		emitSet(bump, commands, compiled_.barriers().beforePass[i]);

		/* the compiled binds first; a body may re-bind an id and the last bind wins */
		const auto& declaration = compiled_.graph().declaration;
		for (const auto& resolved : declaration.passes[passes[i].index].resolved) {
			const auto& desc = declaration.resources[resolved.view.handle.index].desc;
			if (desc.is<ImageDesc>()) {
				commands.bindImage(resolved.id, resolved.view);
			} else if (desc.is<BufferDesc>()) {
				commands.bindBuffer(resolved.id, resolved.view.handle, 0uLL, ~0uLL);
			} else {
				// shortcut: no accel/set bind command yet, add one when a pass needs it
				::hg::assertd(false);
			}
		}

		if (bodies_[i] != nullptr) {
			const auto& states = compiled_.passStates();
			auto context = PassContext {
				state_,
				commands,
				pipelines_.empty() ? nullptr : pipelines_[i],
				states[i],
				declaration.passes[passes[i].index].maxViews,
				frame_,
				&valid_,
				declaration.passes[passes[i].index].effect,
				&specialisation,
				&request_,
				i < compiled_.attachments().size() ? &compiled_.attachments()[i] : nullptr,
				&slot->descs[i]
			};
			bodies_[i]->record(context);
		}

		for (const auto set : after[i]) {
			emitSet(bump, commands, *set);
		}

		span.reset();
		commands.end();

		/* acquired after the body: a body that parks resumes on any worker, and pools are keyed (slot, worker) */
		auto& pool = _pools.acquire(slot_);
		const auto thread = scheduler::thread::self::getIdx();
		auto& cmd = take(slot_, thread, pool);
		recordInto(commands, cmd, slot_, thread, resolver, StringView { compiled_.graph().declaration.passes[passes[i].index].name });
		buffers[at_] = &cmd;
		::hg::assertd(scheduler::thread::self::getIdx() == thread);
	};

	if (not order.empty()) {
		watch.reset();
		/* the queued tasks use this stack frame: a throwing `exec` drops the unqueued count and joins them before unwinding */
		for (u32 at = 0uL; at < order.size(); ++at)
			try {
				_scheduler.exec(
					scheduler::task::make_task(
						[&, at] {
							try {
								recordPass(at);
							} catch (...) {
								concurrent::SpinLock guard { _lock };
								if (not failure) {
									failure = std::current_exception();
								}
							}

							if (remaining.fetch_sub(1uL) == 1uL) {
								done.set();
							}
						}
					)
				);
			} catch (...) {
				const auto unqueued = static_cast<u32>(order.size()) - at;
				if (remaining.fetch_sub(unqueued) != unqueued) {
					done.wait();
				}
				throw;
			}

		done.wait();
		watch.emplace();
	}

	if (failure) {
		/* nothing is submitted or marked; the slot stays retire-able */
		std::rethrow_exception(failure);
	}

	/* the frame end barriers, plus the exit barriers of an empty branch that sits behind the last pass */
	{
		auto bump = render::RecordingBump { _memory.frame(slot_) };
		/* one set per branch behind the last pass plus the frame end: inline, so the common case never allocates */
		auto tail = InlineAutoArray<std::pair<ImageBarriers, BufferBarriers>, 4uL> {};
		const auto convertTail = [&](ref<const BarrierSet> set_) {
			auto images = ImageBarriers { engine::memory::alloc<vk::ImageMemoryBarrier2>(bump) };
			auto buffers = BufferBarriers { engine::memory::alloc<vk::BufferMemoryBarrier2>(bump) };
			convert(set_, state_, external_, images, buffers);
			tail.emplace_back(std::move(images), std::move(buffers));
		};
		for (const auto set : before[count]) {
			convertTail(*set);
		}

		convertTail(compiled_.barriers().frameEnd);
		if (std::ranges::any_of(tail, [](const auto& pair_) { return not pair_.first.empty() || not pair_.second.empty(); })) {
			auto& pool = _pools.acquire(slot_);
			const auto thread = scheduler::thread::self::getIdx();
			auto& cmd = take(slot_, thread, pool);

			auto commands = render::cmd::RenderCommandBuffer { bump };
			commands.begin();
			for (const auto& [images, buffers] : tail) {
				emit(commands, images, buffers);
			}

			commands.end();

			recordInto(commands, cmd, slot_, thread, resolver);
			buffers.push_back(&cmd);
			::hg::assertd(scheduler::thread::self::getIdx() == thread);
		}
	}

	/* a fresh persistent image is in UNDEFINED, while the derived barriers assume its resting layout: transition it
	 * in its own one-shot submit, outside the frame, so a throwing pass cannot leave it half-initialised */
	auto& fresh = slot->fresh;
	fresh.clear();
	if (_store != nullptr) {
		const auto& decl = compiled_.graph().declaration;
		auto lazy = Opt<std::decay_t<decltype(initialStates(compiled_.graph()))>> {};
		for (const auto& backing : backings_) {
			if (_store->initialised(backing.resource)) {
				continue;
			}

			if (not lazy.has_value()) {
				lazy = initialStates(compiled_.graph());
			}

			const auto& states = *lazy;
			const auto index = backing.handle.index % static_cast<u32>(decl.resources.size());
			const auto& resting = decl.resources[index].resting;
			if (not states[index].has_value() || not states[index]->image || not resting.has_value()) {
				continue;
			}

			auto view = whole(backing.handle);
			view.aspect = states[index]->aspect;
			auto set = BarrierSet {};
			set.images.push_back(
				ImageBarrier {
					.view = view,
					.srcStage = {},
					.dstStage = stageOf(PassKind::eGraphics, resting->access),
					.srcAccess = {},
					.dstAccess = accessOf(resting->access),
					.oldLayout = vk::ImageLayout::eUndefined,
					.newLayout = resting->layout
				}
			);

			auto& pool = _pools.acquire(slot_);
			const auto thread = scheduler::thread::self::getIdx();
			auto& cmd = take(slot_, thread, pool);
			auto bump = render::RecordingBump { _memory.frame(slot_) };
			auto commands = render::cmd::RenderCommandBuffer { bump };
			commands.begin();
			emitSet(bump, commands, set);
			commands.end();
			recordInto(commands, cmd, slot_, thread, resolver);
			::hg::assertd(scheduler::thread::self::getIdx() == thread);
			fresh.emplace_back(backing.resource, &cmd);
		}
	}

	auto& infos = slot->infos;
	infos.clear();
	infos.reserve(buffers.size());
	for (const auto cmd : buffers) {
		infos.emplace_back(cmd->vkCommandBuffer());
	}

	auto value = 0uLL; {
		/* the queue's own lock: sibling executors and the legacy queue submits share it, and values must reach it in order */
		concurrent::SpinLock submit { _device->graphicsQueue()->submitMutex() };
		value = timeline_.signal();
		auto& signals = slot->signals;
		sync_.signalInfos(signals, vk::SemaphoreSubmitInfo { timeline_.semaphore(), value, vk::PipelineStageFlagBits2::eAllCommands });
		auto& waits = slot->waits;
		sync_.waitInfos(waits);
		const auto queue = _device->graphicsQueue()->vkQueue();

		/* checked under the submit lock: a sibling target sharing the backing either went first or comes after */
		auto& prologue = slot->prologue;
		prologue.clear();
		auto& transitioned = slot->transitioned;
		transitioned.clear();
		for (const auto& [resource, cmd] : fresh) {
			if (not _store->initialised(resource)) {
				prologue.emplace_back(cmd->vkCommandBuffer());
				transitioned.push_back(resource);
			}
		}

		if (not prologue.empty()) {
			driver::vk::submit2(queue, prologue, {}, {});
			/* until the frame submit lands, the prologue has no timeline value */
			slot->orphaned = true;
			for (const auto resource : transitioned) {
				_store->markInitialised(resource);
			}
		}

		/* a throwing submit leaves `value` unsignalled: it never escapes this function, so nothing waits on it, and the next submit's higher value passes it. No host signal: earlier submits are still pending (VUID-vkSignalSemaphore-pSignalInfo-03259) */
		driver::vk::submit2(queue, infos, waits, signals);
		slot->orphaned = false;
	}

	slot->last = value;
	slot->pending = true;

	if (_store != nullptr) {
		for (const auto resource : written_) {
			_store->markWritten(resource);
		}
	}

	return value;
}

void Executor::retire(const u32 slot_, ref<driver::vk::VkTimeline> timeline_) {
	ptr<SlotState> slot; {
		concurrent::SpinLock guard { _lock };
		auto& entry = _slots[slot_];
		if (entry == nullptr) {
			entry = make_uptr<SlotState>();
		}

		slot = entry.get();
	}

	if (slot->orphaned) {
		const auto queue = _device->graphicsQueue();
		// shortcut: vkQueueWaitIdle needs the queue's host sync, so it blocks under its spin lock; only after a throwing frame submit. Upgrade: give the prologue its own timeline value
		concurrent::SpinLock submit { queue->submitMutex() };
		queue->vkQueue().waitIdle();
		slot->orphaned = false;
	}

	_pools.reset(slot_, timeline_, slot->last);
	slot->pending = false;
	/* every recording's bump is gone by now (released at the end of its scope) */
	_memory.frame(slot_).reset();
	/* one retention cycle per slot retire, not per frame: the decay in `RenderAllocator` is tuned to this cadence */
	_memory.endFrame();

	concurrent::SpinLock guard { _lock };
	for (auto& [key, list] : _buffers) {
		if (key.first == slot_) {
			list->used = 0uL;
			if (list->desc != nullptr) {
				list->desc->reset();
				list->upload->reset();
			}
		}
	}
}

void Executor::release(const u32 slot_, ref<driver::vk::VkTimeline> timeline_) {
	retire(slot_, timeline_);
	// shortcut: the slot's command pools and buffers stay allocated, ids are never reused; free them with the pools in 12.2.
	// the caller owns the slot here (retired, no recording left), so the arena release needs no `_lock`
	_memory.release(slot_);
	concurrent::SpinLock guard { _lock };
	_slots.erase(slot_);
}

u64 Executor::bufferCount() const {
	concurrent::SpinLock guard { _lock };
	auto total = 0uLL;
	for (const auto& [key, list] : _buffers) {
		total += list->all.size();
	}

	return total;
}

std::array<ptr<const void>, 3uz> Executor::scratchFingerprint(const u32 slot_) const {
	concurrent::SpinLock guard { _lock };
	const auto found = _slots.find(slot_);
	if (found == _slots.end() || found->second == nullptr) {
		return {};
	}

	const auto& slot = *found->second;
	/* the first filled entry: an exit anchors at `before[0]` only for a table without passes, which the compiler drops */
	const auto filled = FindIf(slot.before.begin(), slot.before.end(), [](const auto& set_) { return not set_.empty(); });
	return { slot.order.data(), filled == slot.before.end() ? nullptr : filled->data(), slot.infos.data() };
}

ref<engine::accel::AccelCommandBuffer> Executor::take(const u32 slot_, const u64 thread_, ref<graphics::CommandPool> pool_) {
	ptr<BufferList> list; {
		concurrent::SpinLock guard { _lock };
		auto& entry = _buffers[std::make_pair(slot_, thread_)];
		if (entry == nullptr) {
			entry = make_uptr<BufferList>();
		}

		list = entry.get();
	}

	/* a list is only touched by its own worker while recording, and by `retire` once the slot is idle */
	if (list->used == list->all.size()) {
		list->all.push_back(pool_.make());
	}
	return list->all[list->used++];
}

/**/

namespace {
	[[nodiscard]] vk::ImageSubresourceRange rangeOf(ref<const ResourceView> view_) noexcept {
		return vk::ImageSubresourceRange {
			view_.aspect,
			view_.mips.first,
			view_.mips.count == Range::remaining ? VK_REMAINING_MIP_LEVELS : view_.mips.count,
			view_.layers.first,
			view_.layers.count == Range::remaining ? VK_REMAINING_ARRAY_LAYERS : view_.layers.count
		};
	}

	/** Handles that resolve to nothing (not backed this frame) are skipped. */
	void convert(
		ref<const BarrierSet> set_,
		ref<const FrameState> state_,
		ref<const Executor::ResolveFn> external_,
		ref<ImageBarriers> images_,
		ref<BufferBarriers> buffers_
	) {
		images_.reserve(set_.images.size());
		buffers_.reserve(set_.buffers.size());

		const auto resolve = [&](const ResourceHandle handle_) -> Opt<DeviceResource> {
			if (auto found = state_.resource(handle_); found.has_value()) {
				return found;
			}
			if (external_) {
				return external_(handle_);
			}

			return None;
		};

		for (const auto& barrier : set_.images) {
			const auto resolved = resolve(barrier.view.handle);
			if (not resolved.has_value() || not resolved->image) {
				continue;
			}

			images_.emplace_back(
				vk::ImageMemoryBarrier2 {
					barrier.srcStage, barrier.srcAccess, barrier.dstStage, barrier.dstAccess,
					barrier.oldLayout, barrier.newLayout, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
					resolved->image, rangeOf(barrier.view)
				}
			);
		}

		for (const auto& barrier : set_.buffers) {
			const auto resolved = resolve(barrier.view.handle);
			if (not resolved.has_value() || not resolved->buffer) {
				continue;
			}

			buffers_.emplace_back(
				vk::BufferMemoryBarrier2 {
					barrier.srcStage, barrier.srcAccess, barrier.dstStage, barrier.dstAccess,
					VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, resolved->buffer, 0uLL, VK_WHOLE_SIZE
				}
			);
		}
	}

	void emit(ref<engine::render::cmd::RenderCommandBuffer> commands_, ref<const ImageBarriers> images_, ref<const BufferBarriers> buffers_) {
		if (not images_.empty() || not buffers_.empty()) {
			commands_.barrier(images_, buffers_);
		}
	}
}
