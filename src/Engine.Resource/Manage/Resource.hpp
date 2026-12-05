#pragma once

#include <Engine.Common/__macro.hpp>
#include <Engine.Common/Sal.hpp>

#include "ResourceBase.hpp"
#include "TypedManageGuard.hpp"
#include "../ResourceUsageFlag.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets.Type;
import Engine.Common;
#endif

namespace hg::engine::resource {
	template <typename ManagedType_>
	class macro_novtable Resource :
		public ResourceBase {
	public:
		using this_type = Resource<ManagedType_>;

		using value_type = ManagedType_;
		using loaded_flag_type = u8;

	protected:
		/**
		 * Default constructor
		 *
		 * @author Julius
		 * @date 27.08.2021
		 */
		constexpr Resource() noexcept:
			ResourceBase(),
			_value(nullptr) {}

		template <typename Type_ = ManagedType_> requires std::is_default_constructible_v<Type_>
		constexpr Resource(std::in_place_t) noexcept(std::is_nothrow_default_constructible_v<Type_>) :
			ResourceBase(),
			_value(make_ptr<value_type>()) {
			this->drawSerial();
		}

		constexpr Resource(value_type* __restrict value_) noexcept :
			ResourceBase(),
			_value(value_) {
			if (_value != nullptr) {
				this->drawSerial();
			}
		}

		template <typename... Args_> requires std::is_constructible_v<value_type, Args_...>
		constexpr Resource(Args_&&... args_) noexcept(std::is_nothrow_constructible_v<value_type, Args_...>) :
			ResourceBase(),
			_value(make_ptr<value_type, Args_...>(std::forward<Args_>(args_)...)) {
			this->drawSerial();
		}

	public:
		/**
		 * Destructor
		 *
		 * @author Julius
		 * @date 27.08.2021
		 */
		~Resource() override = default;

	private:
		__restricted_ptr<value_type> _value;

	public:
		[[nodiscard]] loaded_flag_type loaded() const noexcept override {
			return static_cast<loaded_flag_type>(_value != nullptr);
		}

		/** Tick thread after extract only; no guard. */
		[[nodiscard]] ptr<const value_type> peek() const noexcept {
			return _value;
		}

	protected:
		[[nodiscard]] nmpt<void> value() const noexcept override {
			return _value;
		}

		[[nodiscard]] ptr<value_type> exchangeValue(ptr<value_type> next_) noexcept {
			const auto prev = _value;
			_value = next_;
			return prev;
		}

	public:
		/**
		 * Replace the payload in place (holders keep their handle) and draw a new serial
		 *
		 * @details Does not wait for the device; the caller retires the returned payload when safe.
		 *  Requires a loaded resource.
		 *
		 * @details The serial is drawn after the new payload is installed, under the write guard. `serial()` is only
		 *  meaningful while holding an acquired guard: a reader without one may see the old serial with the new payload
		 *  or the reverse, so compare serials only inside a guard.
		 *
		 * @returns The previous payload.
		 */
		[[nodiscard]] value_type swap(mref<value_type> next_) {
			assertd(_value != nullptr);
			auto guard = this->acquire(ResourceUsageFlag::eWrite);
			auto old = value_type { std::move(*_value) };
			*_value = std::move(next_);
			this->drawSerial();
			return old;
		}

	public:
		/**
		 * Acquire this resource to use
		 *
		 * @author Julius
		 * @date 28.08.2021
		 *
		 * @param  flags_ (Optional) The flags.
		 *
		 * @returns A TypedManageGuard instance.
		 */
		template <typename Type_ = ManagedType_> requires std::is_same_v<Type_, ManagedType_>
		[[nodiscard]] TypedManageGuard<Type_> acquire(
			const ResourceUsageFlags flags_ = ResourceUsageFlag::eDefault
		) {
			auto guard = static_cast<ptr<ResourceBase>>(this)->acquire(flags_);
			return static_cast<mref<TypedManageGuard<Type_>>>(guard);
		}

		/**
		 * Attempts to acquire this resource to use
		 *
		 * @author Julius
		 * @date 28.08.2021
		 *
		 * @param  guard_ The guard.
		 * @param  flags_ (Optional) The flags.
		 *
		 * @returns True if it succeeds, false if it fails.
		 */
		template <typename Type_ = ManagedType_> requires std::is_same_v<Type_, ManagedType_>
		[[nodiscard]] bool try_acquire(
			_Out_ ref<TypedManageGuard<Type_>> guard_,
			const ResourceUsageFlags flags_ = ResourceUsageFlag::eDefault
		) noexcept {
			return static_cast<ptr<ResourceBase>>(this)->try_acquire(static_cast<ref<ManageGuard>>(guard_), flags_);
		}
	};
}
