#pragma once

#include "Notice.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Async;
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class NotificationCenter {
	public:
		explicit NotificationCenter(ref<UiQueue> queue_);

		~NotificationCenter();

	public:
		std::function<void()> onChanged;

	private:
		struct Runtime {
			bool dismissed = false;
			bool hovered = false;
			bool faded = false;
			bool armed = false;
			std::chrono::steady_clock::time_point deadline;
		};

	private:
		ref<UiQueue> _queue;
		/** Queued closures hold it weakly, the destructor drops it so they skip a dead centre */
		sptr<bool> _alive;
		std::atomic_uint64_t _nextId;

		std::deque<Notice> _history;
		DenseMap<u64, Runtime> _runtime;
		/** Posted id to the id of the notice it was merged into by its group */
		DenseMap<u64, u64> _alias;
		Vector<u64> _visible;
		bool _playMode;
		u32 _unread;

		Vector<std::pair<u64, std::function<void()>>> _subscribers;
		u64 _nextSubscription = 1uLL;
		// Guards the two members above only; never held across a hook (no fiber park, hooks run outside).
		mutable concurrent::SpinMutex _subscribersMtx;

	public:
		/** Any thread (subscribers are guarded; hooks run on the notifying thread): removable change hook next to the single onChanged slot; returns the id for unsubscribe */
		[[nodiscard]] u64 subscribe(std::function<void()> fn_);

		void unsubscribe(const u64 id_);

		[[nodiscard]] size_t subscriberCount() const noexcept {
			return withLock(_subscribersMtx, [&] { return _subscribers.size(); });
		}

	public:
		/** Thread-safe: the id comes from an atomic counter, the notice is applied through the UiQueue */
		u64 post(mref<Notice> notice_);

		/** Thread-safe: turns a running progress notice into its result card (clears progress, re-arms the fade) */
		void complete(const u64 id_, const NoticeSeverity severity_, String title_, String description_);

		/** UI tick only */
		void apply(mref<Notice> notice_);

		void tick(const std::chrono::steady_clock::time_point now_);

		void dismiss(const u64 id_);

		void setHovered(const u64 id_, const bool hovered_);

		void setPlayMode(const bool playMode_);

		void markRead();

		[[nodiscard]] std::span<const u64> visible() const;

		/** Notices with progress, dismissed or not */
		[[nodiscard]] Vector<u64> running() const;

		[[nodiscard]] ref<const std::deque<Notice>> history() const;

		[[nodiscard]] u32 unread() const;

		/** Expires with the centre; observers use it to go inert instead of touching a dead centre. */
		[[nodiscard]] wptr<bool> aliveToken() const noexcept;

	private:
		void rebuild();

		void changed() const;

		/** Maps a posted id to the notice that survived its group merge */
		[[nodiscard]] u64 resolve(const u64 id_) const;
	};
}
