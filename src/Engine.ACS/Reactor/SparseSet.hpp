#pragma once

#include "../Handle/Handle.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	/**
	 * Paged sparse set of the handles of one domain; not thread-safe.
	 * The sparse index is the slot, the dense array holds whole keys, so a key with a stale uid is never a member.
	 */
	class SparseSet {
	public:
		constexpr static u32 pageSize = 4096u;

	private:
		struct Page {
			Array<u32, pageSize> positions;
		};

	public:
		explicit SparseSet(const DomainId domain_) noexcept;

	public:
		/**
		 * @returns false if already contained (also with another uid at the same slot), invalid, or of another domain
		 */
		bool insert(const Handle handle_);

		/**
		 * Swaps the last dense entry into the hole.
		 */
		bool erase(const Handle handle_);

		/**
		 * Keeps the pages.
		 */
		void clear() noexcept;

	public:
		[[nodiscard]] bool contains(const Handle handle_) const noexcept;

		[[nodiscard]] u32 size() const noexcept;

		/**
		 * The span is invalidated by insert, erase and clear.
		 */
		[[nodiscard]] std::span<const Handle> dense() const noexcept;

		[[nodiscard]] DomainId domain() const noexcept;

	private:
		DomainId _domain;
		Vector<uptr<Page>> _pages;
		Vector<Handle> _dense;

	private:
		[[nodiscard]] bool validKey(const Handle handle_) const noexcept;

		/**
		 * @returns the dense position of the key (uid must match), or ~0u
		 */
		[[nodiscard]] u32 positionOf(const Handle handle_) const noexcept;

		/**
		 * @returns the dense position held by the key's slot regardless of uid, or ~0u
		 */
		[[nodiscard]] u32 slotPosition(const Handle handle_) const noexcept;
	};
}
