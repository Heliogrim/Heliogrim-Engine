#include "ClusterRegion.hpp"

import Engine.Asserts;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	constexpr u32 pageBytes = 4096u;
	constexpr u32 cacheLine = 64u;

	[[nodiscard]] std::uintptr_t address(ptr<const std::byte> ptr_) noexcept {
		return reinterpret_cast<std::uintptr_t>(ptr_);
	}

	[[nodiscard]] std::align_val_t chunkAlign(ref<const ClusterDesc> desc_) noexcept {
		return std::align_val_t { std::max(desc_.align, cacheLine) };
	}
}

ClusterRegion::ClusterRegion(const ClusterDesc desc_, ref<HandleTable> handles_) :
	_desc(desc_),
	_handles(handles_),
	// Large archetypes get a chunk of whole pages that holds at least one slot.
	_chunkSize(std::max(chunkBytes, (desc_.stride + pageBytes - 1u) / pageBytes * pageBytes)),
	_capacity(0u) {
	if (desc_.stride == 0u || not std::has_single_bit(desc_.align) || desc_.stride % desc_.align != 0u || desc_.actorOffset >= desc_.
		stride) {
		throw std::invalid_argument("ClusterRegion: stride must be a non-zero multiple of a power-of-two align and hold the actor offset");
	}
	_capacity = _chunkSize / desc_.stride;
}

ClusterRegion::~ClusterRegion() {
	releaseAll();
}

ptr<std::byte> ClusterRegion::allocate(const Uid uid_, ref<Handle> out_) {
	const auto [chunk, index] = claim(nullptr);
	auto* const slot = chunk->base + static_cast<size_t>(index) * _desc.stride;
	out_ = _handles.acquire(reinterpret_cast<ptr<Actor>>(slot + _desc.actorOffset), uid_);
	if (out_ == Handle {}) {
		// Domain full: undo the claim.
		chunk->liveMask[index / 64u] &= ~(1uLL << (index % 64u));
		if (--chunk->live == 0u && chunk->retired == 0u) {
			release(chunk);
		}
		return nullptr;
	}

	chunk->handles[index] = out_;
	return slot;
}

std::span<ptr<std::byte>> ClusterRegion::allocate(const size_t count_, const std::span<Handle> out_) {
	::hg::assertrt(out_.size() >= count_);
	_batch.resize(count_);
	size_t done = 0uLL;
	// Stops early when the domain is full; the result then holds fewer than `count_` slots.
	while (done < count_ && (_batch[done] = allocate(nextUid(), out_[done])) != nullptr) {
		++done;
	}
	return std::span { _batch.data(), done };
}

void ClusterRegion::free(const ptr<std::byte> slot_) {
	const auto [chunk, index] = find(slot_);
	if (chunk == nullptr || not(chunk->liveMask[index / 64u] & (1uLL << (index % 64u)))) {
		return;
	}
	_handles.release(chunk->handles[index]);
	chunk->handles[index] = Handle {};
	chunk->liveMask[index / 64u] &= ~(1uLL << (index % 64u));
	++chunk->churn;
	if (--chunk->live == 0u && chunk->retired == 0u) {
		release(chunk);
	}
}

void ClusterRegion::retire(const ptr<std::byte> slot_) {
	const auto [chunk, index] = find(slot_);
	if (chunk == nullptr || not(chunk->liveMask[index / 64u] & (1uLL << (index % 64u)))) {
		return;
	}
	_handles.release(chunk->handles[index]);
	chunk->handles[index] = Handle {};
	chunk->liveMask[index / 64u] &= ~(1uLL << (index % 64u));
	chunk->retiredMask[index / 64u] |= 1uLL << (index % 64u);
	++chunk->churn;
	--chunk->live;
	++chunk->retired;
}

bool ClusterRegion::reclaim() {
	Vector<ptr<const Chunk>> empty {};
	bool reclaimed = false;
	for (const auto& chunk : _chunks) {
		if (chunk->retired == 0u) {
			continue;
		}
		std::ranges::fill(chunk->retiredMask, 0uLL);
		chunk->retired = 0u;
		reclaimed = true;
		if (chunk->live == 0u) {
			empty.emplace_back(&*chunk);
		}
	}
	for (const auto* const chunk : empty) {
		release(chunk);
	}
	return reclaimed;
}

void ClusterRegion::releaseAll() {
	for (const auto& chunk : _chunks) {
		for (const auto handle : chunk->handles) {
			_handles.release(handle);
		}
		::operator delete(chunk->base, _chunkSize, chunkAlign(_desc));
	}
	_chunks.clear();
	_byBase.clear();
}

Handle ClusterRegion::handleOf(const ptr<const std::byte> slot_) const {
	const auto [chunk, index] = find(slot_);
	if (chunk == nullptr || not(chunk->liveMask[index / 64u] & (1uLL << (index % 64u)))) {
		return Handle {};
	}
	return chunk->handles[index];
}

void ClusterRegion::forEachChunk(const FnRef<void(ptr<std::byte>, u32, u32, ptr<const u64>)> fn_) const {
	for (const auto& chunk : _chunks) {
		fn_(chunk->base, _capacity, _desc.stride, chunk->liveMask.data());
	}
}

ChunkStats ClusterRegion::stats(const u32 chunk_) const {
	const auto& chunk = *_chunks[chunk_];
	u32 highest = 0u;
	for (u32 word = static_cast<u32>(chunk.liveMask.size()); word-- > 0u;) {
		if (chunk.liveMask[word] != 0uLL) {
			highest = word * 64u + 64u - static_cast<u32>(std::countl_zero(chunk.liveMask[word]));
			break;
		}
	}
	return ChunkStats { .live = chunk.live, .capacity = _capacity, .holes = highest - chunk.live, .churn = chunk.churn };
}

u32 ClusterRegion::chunkCount() const noexcept {
	return static_cast<u32>(_chunks.size());
}

ref<const ClusterDesc> ClusterRegion::desc() const noexcept {
	return _desc;
}

RelocationTable ClusterRegion::debugMoveChunk(const u32 chunk_, const FnRef<void(ptr<std::byte>, ptr<std::byte>)> relocate_) {
	auto* const source = &*_chunks[chunk_];
	Vector<RelocationEntry> moved {};
	moved.reserve(source->live);

	for (u32 index = 0u; index < _capacity; ++index) {
		if (not(source->liveMask[index / 64u] & (1uLL << (index % 64u)))) {
			continue;
		}
		const auto [chunk, slot] = claim(source);
		auto* const from = source->base + static_cast<size_t>(index) * _desc.stride;
		auto* const to = chunk->base + static_cast<size_t>(slot) * _desc.stride;
		relocate_(from, to);

		chunk->handles[slot] = source->handles[index];
		_handles.rebind(chunk->handles[slot], reinterpret_cast<ptr<Actor>>(to + _desc.actorOffset));
		moved.emplace_back(RelocationEntry { from, to });
	}

	release(source);
	return RelocationTable { _desc.stride, ::hg::move(moved) };
}

ClusterRegion::Slot ClusterRegion::claim(const ptr<const Chunk> exclude_) {
	Chunk* chunk = nullptr;
	// shortcut: linear scan for a non-full chunk, add a free-chunk list if regions grow past a few hundred chunks
	for (const auto& candidate : _chunks) {
		if (&*candidate != exclude_ && candidate->live + candidate->retired < _capacity) {
			chunk = &*candidate;
			break;
		}
	}

	if (chunk == nullptr) {
		// shortcut: no engine page allocator, so empty chunks go back to the heap and not to the OS; switch once the engine has a page allocator
		auto* const base = static_cast<ptr<std::byte>>(::operator new(_chunkSize, chunkAlign(_desc)));
		const auto words = (_capacity + 63u) / 64u;
		auto& created = *new Chunk {
			.base = base,
			.liveMask = Vector<u64>(words, 0uLL),
			.retiredMask = Vector<u64>(words, 0uLL),
			.handles = Vector<Handle>(_capacity)
		};
		_chunks.emplace_back([](ref<Chunk> chunk_) { delete &chunk_; }, created);
		chunk = &created;
		_byBase.insert(std::ranges::upper_bound(_byBase, address(base), std::less<> {}, chunkAddress), chunk);
	}

	// The lowest free bit is below capacity because the chunk is not full.
	for (u32 word = 0u; ; ++word) {
		const auto taken = chunk->liveMask[word] | chunk->retiredMask[word];
		if (~taken != 0uLL) {
			const auto bit = static_cast<u32>(std::countr_one(taken));
			chunk->liveMask[word] |= 1uLL << bit;
			++chunk->live;
			++chunk->churn;
			return Slot { chunk, word * 64u + bit };
		}
	}
}

std::uintptr_t ClusterRegion::chunkAddress(const ptr<const Chunk> chunk_) noexcept {
	return address(chunk_->base);
}

ClusterRegion::Slot ClusterRegion::find(const ptr<const std::byte> slot_) const {
	const auto ptr = address(slot_);
	const auto next = std::ranges::upper_bound(_byBase, ptr, std::less<> {}, chunkAddress);
	if (next == _byBase.begin()) {
		return Slot { nullptr, 0u };
	}
	auto* const chunk = *std::prev(next);
	const auto offset = ptr - chunkAddress(chunk);
	if (offset >= static_cast<std::uintptr_t>(_capacity) * _desc.stride) {
		return Slot { nullptr, 0u };
	}
	return Slot { chunk, static_cast<u32>(offset / _desc.stride) };
}

void ClusterRegion::release(const ptr<const Chunk> chunk_) {
	_byBase.erase(std::ranges::find(_byBase, chunk_));
	const auto it = std::ranges::find_if(_chunks, [chunk_](const auto& entry_) { return &*entry_ == chunk_; });
	::operator delete(chunk_->base, _chunkSize, chunkAlign(_desc));
	_chunks.erase(it);
}
