#pragma once

#include <Engine.Common/ThreadSafety.hpp>

#include "Resource.hpp"
#include "RetireSink.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Async;
import Engine.Common;
import std;
#endif

namespace hg::engine::resource {
	template <typename ManagedType_>
	class CopyOnWriteResource :
		public InheritMeta<CopyOnWriteResource<ManagedType_>, Resource<ManagedType_>>,
		public CopyOnWriteBase {
	public:
		using this_type = CopyOnWriteResource<ManagedType_>;
		using underlying_type = Resource<ManagedType_>;

		using value_type = typename underlying_type::value_type;
		using guard_type = TypedManageGuard<value_type>;

		/** Per instance; nullptr marks a borrowed value that is never freed. */
		using free_fn = void (*)(ptr<value_type>);

	public:
		CopyOnWriteResource(Arc<RetireSink> sink_, ptr<value_type> initial_, free_fn free_) :
			InheritMeta<CopyOnWriteResource<ManagedType_>, Resource<ManagedType_>>(initial_),
			_sink(::std::move(sink_)),
			_free(free_) {
			::hg::assertd(_sink != nullptr);
		}

		~CopyOnWriteResource() override {
			_sink->unstaged(static_cast<ptr<CopyOnWriteBase>>(this));
			retire(this->exchangeValue(nullptr));
			retire(_staged);
			_staged = nullptr;
		}

	private:
		::hg::concurrent::FiberMutex _lck;
		Arc<RetireSink> _sink;
		free_fn _free;
		ptr<value_type> _staged = nullptr;
		u64 _version = 0uLL;

		void retire(ptr<value_type> value_) const {
			if (value_ == nullptr) {
				return;
			}
			_sink->defer([fn = _free, value_] { if (fn) { fn(value_); } });
		}

	public:
		/** Any thread. A previously staged, never published value is deferred. */
		void stage(ptr<value_type> next_) {
			_lck.lock();
			::hg::assertd(next_ == nullptr || (next_ != _staged && next_ != this->peek()));
			const auto replaced = _staged;
			_staged = next_;
			_lck.unlock();

			_sink->staged(static_cast<ptr<CopyOnWriteBase>>(this));
			retire(replaced);
		}

		/** Never-published resource only (a fresh build the caller restages elsewhere): hands the value over without freeing it.
		 * The destination's free fn frees it later: pass it only to a CoW with the same free fn and sink. */
		[[nodiscard]] ptr<value_type> detach() {
			::hg::assertd(_version == 0uLL && _staged == nullptr);
			return this->exchangeValue(nullptr);
		}

		/** Extract only. Keeps the value staged when the lock is held (next publish retries). */
		[[nodiscard]] bool publish() override {
			if (not _lck.try_lock()) {
				return false;
			}

			ptr<value_type> old = nullptr;
			if (_staged != nullptr) {
				old = this->exchangeValue(_staged);
				_staged = nullptr;
				++_version;
				this->drawSerial(); // the serial is the import identity, a publish must move it
			}
			_lck.unlock();

			retire(old);
			return true;
		}

	public:
		/** Publish count; changes exactly when a staged value became visible. Tick thread, after extract. */
		[[nodiscard]] u64 version() const noexcept {
			return _version;
		}

		// The RAII accessors release in another function, which the analysis cannot follow.
		[[nodiscard]] ManageGuard acquire(const ResourceUsageFlags flags_) override HG_NO_THREAD_SAFETY_ANALYSIS {
			_lck.lock();
			return guard_type { this, flags_, ::hg::concurrent::adopt_lock };
		}

		[[nodiscard]] bool try_acquire(
			_Out_ ref<ManageGuard> guard_,
			const ResourceUsageFlags flags_
		) noexcept override HG_NO_THREAD_SAFETY_ANALYSIS {
			if (not _lck.try_lock()) {
				return false;
			}

			guard_ = guard_type { this, flags_, ::hg::concurrent::adopt_lock };
			return true;
		}

	protected:
		void release(const ResourceUsageFlags flags_) override HG_NO_THREAD_SAFETY_ANALYSIS {
			_lck.unlock();
		}
	};
}
