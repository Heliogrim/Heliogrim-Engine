#pragma once

#include <span>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	/**
	 * Marks a consumed message type for its component [20]; the message type itself carries component_type.
	 */
	template <typename Component_>
	struct Message {
		using component_type = Component_;
	};

	/**
	 * Signature marker [18]: the range itself comes with the consumed-message plan.
	 */
	template <typename T_>
	class Each;

	/**
	 * A view over one subject's consumed messages [41]: owns nothing, contiguous.
	 */
	template <typename M_>
	class Inbox {
	public:
		constexpr Inbox() noexcept = default;

		constexpr explicit Inbox(const std::span<M_> records_) noexcept :
			_records(records_) {}

	private:
		std::span<M_> _records {};

	public:
		[[nodiscard]] constexpr auto begin() noexcept {
			return _records.begin();
		}

		[[nodiscard]] constexpr auto end() noexcept {
			return _records.end();
		}

		[[nodiscard]] constexpr auto begin() const noexcept {
			return std::span<const M_> { _records }.begin();
		}

		[[nodiscard]] constexpr auto end() const noexcept {
			return std::span<const M_> { _records }.end();
		}

		[[nodiscard]] constexpr size_t size() const noexcept {
			return _records.size();
		}

		[[nodiscard]] constexpr bool empty() const noexcept {
			return _records.empty();
		}
	};
}
