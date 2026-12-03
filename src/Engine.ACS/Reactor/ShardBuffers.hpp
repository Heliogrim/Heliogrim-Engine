#pragma once

#include <Engine.Common/__macro.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	template <typename Type_>
	class ShardBuffers;

	/**
	 * Move-only claim of one shard; releases the shard on destruction.
	 */
	template <typename Type_>
	class ShardWriter {
	private:
		friend class ShardBuffers<Type_>;

	private:
		ShardWriter(ref<ShardBuffers<Type_>> owner_, const u16 shard_) noexcept :
			_owner(::std::addressof(owner_)),
			_shard(shard_) {}

	public:
		ShardWriter(const ShardWriter&) = delete;

		ShardWriter(ShardWriter&& other_) noexcept :
			_owner(::std::exchange(other_._owner, nullptr)),
			_shard(other_._shard) {}

	public:
		ShardWriter& operator=(const ShardWriter&) = delete;

		ShardWriter& operator=(ShardWriter&& other_) noexcept {
			if (this != ::std::addressof(other_)) {
				release();
				_owner = ::std::exchange(other_._owner, nullptr);
				_shard = other_._shard;
			}
			return *this;
		}

		~ShardWriter() {
			release();
		}

	public:
		void push(Type_&& value_) {
			::hg::assertrt(_owner != nullptr);
			buffer().push_back(::std::move(value_));
		}

		[[nodiscard]] ref<Vector<Type_>> buffer() noexcept {
			::hg::assertrt(_owner != nullptr);
			return _owner->_shards[_shard].items;
		}

	private:
		ptr<ShardBuffers<Type_>> _owner;
		u16 _shard;

	private:
		void release() noexcept {
			if (_owner != nullptr) {
				_owner->release(_shard);
				_owner = nullptr;
			}
		}
	};

	/**
	 * Append-only buffer per shard index (never per thread: a fiber may resume on another worker), one writer each.
	 * Protocol modelled in ShardBuffers.tla: the model's barrier waits for `live = 0`; here drain asserts it,
	 * because the stage runner joins its shards before the barrier.
	 * Release is two steps in this order: `claimed = false`, then `_live` decrement.
	 */
	template <typename Type_>
	class ShardBuffers {
	private:
		friend class ShardWriter<Type_>;

	private:
		constexpr static u32 drainingBit = 1u << 31u;

		struct alignas(CACHE_LINE_SIZE) Shard {
			Vector<Type_> items;
			::std::atomic<bool> claimed { false };
		};

	public:
		explicit ShardBuffers(const u16 shards_) :
			_count(shards_),
			_shards(::std::make_unique<Shard[]>(shards_)) {}

	public:
		/**
		 * Open phase. One live writer per shard index.
		 */
		[[nodiscard]] ShardWriter<Type_> claim(const u16 shard_) noexcept {
			::hg::assertrt(shard_ < _count);
			// A claim during drain sees the draining bit and asserts; a live writer makes drain's CAS fail.
			::hg::assertrt(_live.fetch_add(1u) < drainingBit);
			::hg::assertrt(not _shards[shard_].claimed.exchange(true));
			return ShardWriter<Type_> { *this, shard_ };
		}

		/**
		 * Barrier phase. Asserts that no writer is live and blocks claims (assert) until it returns, hands every shard's items in shard order to fn_ at once,
		 * then clears, also if fn_ throws. The spans are invalid after fn_ returns.
		 */
		void drain(const FnRef<void(::std::span<const ::std::span<Type_>>)> fn_) {
			auto expected = 0u;
			::hg::assertrt(_live.compare_exchange_strong(expected, drainingBit));

			// Items handed to fn_ are dropped on throw, replaying them would double-apply; `Type_` destructors must not throw.
			struct Tail {
			public:
				explicit Tail(ShardBuffers& self_) noexcept :
					_self(self_) {}

			public:
				~Tail() {
					for (u16 shard = 0u; shard < _self._count; ++shard) {
						_self._shards[shard].items.clear();
					}
					_self._live.store(0u);
				}

			private:
				ShardBuffers& _self;
			} tail { *this };

			auto spans = Vector<::std::span<Type_>> {};
			spans.reserve(_count);
			for (u16 shard = 0u; shard < _count; ++shard) {
				spans.push_back(::std::span<Type_> { _shards[shard].items });
			}

			fn_(::std::span<const ::std::span<Type_>> { spans });
		}

		[[nodiscard]] u16 shards() const noexcept {
			return _count;
		}

	private:
		u16 _count;
		::std::unique_ptr<Shard[]> _shards;
		::std::atomic<u32> _live { 0u };

	private:
		void release(const u16 shard_) noexcept {
			// Claim first: once `_live` drops, a drain may finish and a later claim of this shard must not see a stale flag.
			_shards[shard_].claimed.store(false);
			_live.fetch_sub(1u);
		}
	};
}
