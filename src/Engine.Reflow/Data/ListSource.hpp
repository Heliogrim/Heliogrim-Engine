#pragma once

#include "PollRate.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow {
	class BindingBase;

	template <class Key_, class Item_>
	class ListSource {
	public:
		virtual ~ListSource() = default;

	public:
		/** Pulls the list; the version changes only if an item, its key or the order did. No value counts as empty. */
		virtual void refresh() = 0;

		[[nodiscard]] virtual u64 version() const noexcept = 0;

	public:
		[[nodiscard]] virtual u32 count() const noexcept = 0;

		[[nodiscard]] virtual Key_ key(const u32 index_) const = 0;

		[[nodiscard]] virtual ref<const Item_> item(const u32 index_) const = 0;

	public:
		[[nodiscard]] virtual Opt<PollRate> rate(const PollRate fallback_) const noexcept = 0;

		virtual void subscribe(ref<const sptr<BindingBase>> binding_) = 0;
	};
}
