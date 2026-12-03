#pragma once

#include "Handle.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg {
	class Actor;
}

namespace hg::engine::acs {
	/**
	 * Allocates a domain id (1..4095); returns volatileDomain if no id is left. Reuse is safe: uids are never reused.
	 */
	[[nodiscard]] DomainId acquireDomain();

	void releaseDomain(DomainId domain_);

	/**
	 * Paged handle table of one domain; not thread-safe.
	 * A key resolves while its slot holds the same uid; a released slot is free at once. Domain ids above 4095 are
	 * masked into range.
	 */
	class HandleTable {
	public:
		explicit HandleTable(DomainId domain_ = volatileDomain);

		HandleTable(const HandleTable&) = delete;

		HandleTable& operator=(const HandleTable&) = delete;

		~HandleTable() = default;

	public:
		[[nodiscard]] DomainId domain() const noexcept;

		/**
		 * @returns the key of the new entry, or `Handle {}` if the domain is full
		 */
		[[nodiscard]] Handle acquire(const ptr<Actor> address_, Uid uid_);

		/**
		 * @returns the bound actor, laundered and safe to dereference, or nullptr on domain/uid mismatch or released handle.
		 *	Valid until the actor is destroyed or relocated; resolve again after a barrier instead of keeping it.
		 */
		[[nodiscard]] ptr<Actor> resolve(const Handle handle_) const noexcept;

		void rebind(const Handle handle_, const ptr<Actor> address_);

		void release(const Handle handle_);

		/**
		 * Releases every entry and invalidates all outstanding handles.
		 */
		void releaseAll();

		/** Visits every live entry with a laundered actor address; same validity as resolve(). */
		void forEachLive(const FnRef<void(Handle, ptr<Actor>)> fn_) const;

		[[nodiscard]] u32 liveCount() const noexcept;

	private:
		constexpr static u32 pageSize = 4096u;

		struct Entry {
			ptr<Actor> address = nullptr;
			Uid uid = invalidUid;
		};

		// The typed address must keep entries as cheap as the former `ptr<void>`: trivial copy, no extra size.
		static_assert(std::is_trivially_copyable_v<Entry> && sizeof(Entry) == sizeof(ptr<void>) + sizeof(Uid));

		struct Page {
			Entry entries[pageSize];
		};

	private:
		[[nodiscard]] Entry* find(Handle handle_) const noexcept;

		DomainId _domain;
		u32 _size = 0u;
		Vector<std::unique_ptr<Page>> _pages;
		Vector<u32> _free;
	};
}
