#include "FrameState.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

FrameState::FrameState(
	sptr<graphics::Device> device_,
	ref<ResourcePool> pool_,
	Arci<const CompiledGraph> compiled_,
	SceneCounts counts_,
	const TargetExtent target_
) :
	_device(std::move(device_)),
	_pool(pool_),
	_compiled(std::move(compiled_)),
	_sizes(_device, std::move(counts_)),
	_target(target_),
	_plan(planAliases(_compiled->graph(), _compiled->lifetimes(), _sizes, _target)),
	_blocks(_plan.blocks.size()) {}

FrameState::~FrameState() {
	release();
}

bool FrameState::activate(Vector<ResourceHandle> switchedOff_) {
	_off = std::move(switchedOff_);
	const auto isOff = [&](const ResourceHandle handle_) {
		return std::ranges::find(_off, handle_) != _off.end();
	};

	auto backed = true;
	for (u32 idx = 0u; idx < _plan.blocks.size(); ++idx) {
		auto residents = Vector<ResourceHandle> {};
		for (const auto& [handle, placement] : _plan.placement) {
			if (placement.block == idx) {
				residents.push_back(handle);
			}
		}

		const auto off = not residents.empty() && std::ranges::all_of(residents, isOff);

		if (off) {
			for (const auto handle : residents) {
				if (const auto found = _resources.find(handle); found != _resources.end()) {
					_views.erase(handle.index);
					_sizes.destroy(found->second);
					_resources.erase(found);
				}
			}

			if (_blocks[idx].has_value()) {
				_pool.release(*_blocks[idx], true);
				_blocks[idx] = None;
			}

			continue;
		}

		const auto& heap = _plan.blocks[idx];
		if (heap.size == 0uLL) {
			continue;
		}

		if (not _blocks[idx].has_value()) {
			_blocks[idx] = _pool.acquireBlock(heap.size, heap.alignment, heap.memoryTypeBits);
			if (not _blocks[idx].has_value()) {
				backed = false;
				continue;
			}
		}

		for (const auto handle : residents) {
			if (_resources.contains(handle)) {
				continue;
			}

			auto resource = DeviceResource {};
			try {
				resource = _sizes.create(_compiled->graph().declaration.resources[handle.index].desc, _target);
				const auto offset = _blocks[idx]->block.offset + _plan.placement.at(handle).offset;
				if (resource.image) {
					_device->vkDevice().bindImageMemory(resource.image, _blocks[idx]->block.memory, offset);
					const auto& image = std::get<ImageDesc>(_compiled->graph().declaration.resources[handle.index].desc);
					_views[handle.index] = make_uptr<ViewCache>(_device, resource.image, image, _target);
					resource.views = _views[handle.index].get();
				} else if (resource.buffer) {
					_device->vkDevice().bindBufferMemory(resource.buffer, _blocks[idx]->block.memory, offset);
				}
			} catch (...) {
				_views.erase(handle.index);
				_sizes.destroy(resource);
				throw;
			}

			_resources.emplace(handle, resource);
		}
	}

	return backed;
}

bool FrameState::remap(const TargetExtent target_) {
	release();
	_target = target_;
	_plan = planAliases(_compiled->graph(), _compiled->lifetimes(), _sizes, _target);
	_blocks.assign(_plan.blocks.size(), None);
	return activate(_off);
}

namespace {
	bool outgrownAt(
		ref<const CompiledGraph> compiled_,
		const auto& countOf_,
		const ResourceHandle handle_,
		const u64 planned_
	) {
		const auto* buffer = std::get_if<BufferDesc>(&compiled_.graph().declaration.resources[handle_.index].desc);
		return buffer != nullptr && buffer->size.mode == SizeRule::Mode::eSceneCount && planned_ < resolve(buffer->size, countOf_(buffer->size));
	}
}

FrameState::Growth FrameState::grow(const ResourceHandle handle_) {
	const auto placed = _plan.placement.find(handle_);
	const auto count = [&](ref<const SizeRule> rule_) { return _sizes.countOf(rule_, _target); };
	if (placed == _plan.placement.end() || not outgrownAt(*_compiled, count, handle_, placed->second.size)) {
		return Growth::eFits;
	}

	return remap(_target) ? Growth::eGrown : Growth::eFailed;
}

bool FrameState::outgrown(ref<const SceneCounts> counts_) const {
	// the new target is not known here: outgrownAt only looks at scene-count buffers, which ignore it.
	const auto count = [&](ref<const SizeRule> rule_) { return countOf(counts_, rule_, _target); };
	return std::ranges::any_of(
		_plan.placement,
		[&](const auto& entry_) { return outgrownAt(*_compiled, count, entry_.first, entry_.second.size); }
	);
}

TargetExtent FrameState::target() const noexcept {
	return _target;
}

ref<const AliasPlan> FrameState::plan() const noexcept {
	return _plan;
}

ref<const Arci<const CompiledGraph>> FrameState::compiled() const noexcept {
	return _compiled;
}

Opt<DeviceResource> FrameState::resource(const ResourceHandle handle_) const {
	const auto found = _resources.find(handle_);
	if (found == _resources.end()) {
		return None;
	}

	return SomeVal<DeviceResource>(found->second);
}

void FrameState::release() {
	_views.clear();
	for (auto& [handle, resource] : _resources) {
		_sizes.destroy(resource);
	}

	_resources.clear();
	for (auto& block : _blocks) {
		if (block.has_value()) {
			_pool.release(*block);
			block = None;
		}
	}
}
