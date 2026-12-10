#include "RenderCommandAllocator.hpp"

#include <cassert>

import Engine.Asserts;
import Engine.Common;

using namespace hg::engine::render::cmd;
using namespace hg;

RenderCommandAllocator::RenderCommandAllocator() noexcept = default;

RenderCommandAllocator::RenderCommandAllocator(mref<this_type> other_) noexcept :
	_memory(std::move(other_._memory)),
	_bump(std::exchange(other_._bump, nullptr)) {}

RenderCommandAllocator::RenderCommandAllocator(ref<render::RecordingBump> bump_) noexcept :
	_bump(std::addressof(bump_)) {}

RenderCommandAllocator::~RenderCommandAllocator() noexcept {
	assert(_memory.empty());
}

void RenderCommandAllocator::release() {

	for (auto&& memory : _memory) {
		memory.reset();
	}

	_memory.clear();
}

void* RenderCommandAllocator::allocateUnique(const size_type size_) {
	if (_bump != nullptr) {
		return _bump->allocate(size_, 16uz);
	}

	void* allocated = nullptr;
	if (_memory.empty() || (allocated = _memory.back()->allocate(size_)) == nullptr) {

		_memory.emplace_back(
			make_uptr<std::pmr::monotonic_buffer_resource>(initial_memory_size, std::pmr::get_default_resource())
		);
		allocated = _memory.back()->allocate(size_);

	}

	return allocated;
}

bool RenderCommandAllocator::deallocateUnique(mref<void*> memory_) {
	::hg::todo_panic();
	return false;
}
