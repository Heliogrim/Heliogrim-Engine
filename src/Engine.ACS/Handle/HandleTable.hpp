#pragma once

#include "Handle.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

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
		[[nodiscard]] Handle acquire(const ptr<void> address_, Uid uid_);

		/**
		 * @returns the bound address, or nullptr on domain/uid mismatch or released handle
		 */
		[[nodiscard]] void* resolve(const Handle handle_) const noexcept;

		void rebind(const Handle handle_, const ptr<void> address_);

		void release(const Handle handle_);

		/**
		 * Releases every entry and invalidates all outstanding handles.
		 */
		void releaseAll();

		void forEachLive(const FnRef<void(Handle, ptr<void>)> fn_) const;

		[[nodiscard]] u32 liveCount() const noexcept;

	private:
		constexpr static u32 pageSize = 4096u;

		struct Entry {
			ptr<void> address = nullptr;
			Uid uid = invalidUid;
		};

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
