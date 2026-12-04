#pragma once

#include <assert.h>
#include <stdint.h>
#include <Engine.Common/Meta/Type.hpp>

#include "../__macro.hpp"
#include "../Cast.hpp"
#include "../Sal.hpp"
#include "../Wrapper.hpp"
#include "../Meta/Concept.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Asserts;
import std;
#endif

namespace hg {
	namespace detail {
		using packed_type = std::uintptr_t;
		using atomic_packed_type = std::atomic_uintptr_t;

		constexpr packed_type packed_shift = 16uLL;
		constexpr packed_type packed_ref_mask =
			0b00000000'00000000'00000000'00000000'00000000'00000000'11111111'11111111;
		constexpr packed_type packed_ptr_mask =
			0b11111111'11111111'11111111'11111111'11111111'11111111'00000000'00000000;
	};

	template <typename PayloadType_, typename DeleterType_ = std::default_delete<PayloadType_>>
	class SharedMemoryReferenceCtrlBlock;

	template <typename PayloadType_>
	class SharedMemoryReference;

	/**/

	template <class Fty_, class Tty_>
	concept IsSmrBiPointerCompatible = std::is_convertible_v<ptr<Fty_>, ptr<Tty_>> || std::derived_from<Tty_, Fty_>;

	template <class Fty_, class Tty_>
	concept IsSmrPointerCompatible = std::is_convertible_v<ptr<Fty_>, ptr<Tty_>>;

	/**/

	template <typename PayloadType_>
	class SharedMemoryReference final {
	public:
		template <typename Ux_>
		friend class ::hg::SharedMemoryReference;

	public:
		using this_type = SharedMemoryReference<PayloadType_>;
		using value_type = std::remove_reference_t<PayloadType_>;

		using ctrl_block_type = SharedMemoryReferenceCtrlBlock<value_type>;

	public:
		constexpr SharedMemoryReference() noexcept :
			_ctrlBlock(nullptr),
			_packed(0) {}

		constexpr SharedMemoryReference(::std::nullptr_t) noexcept :
			_ctrlBlock(nullptr),
			_packed(0) {}

		template <typename CtrlBlockType_ = ctrl_block_type> requires std::is_same_v<CtrlBlockType_, ctrl_block_type>
		constexpr SharedMemoryReference(
			_In_ const non_owning_rptr<CtrlBlockType_> ctrlBlock_,
			_In_ const detail::packed_type packed_
		) noexcept :
			_ctrlBlock(ctrlBlock_),
			_packed(packed_) {}

		SharedMemoryReference(_In_ const this_type& other_) :
			SharedMemoryReference() {

			if (not other_.empty()) {
				*this = std::move(other_._ctrlBlock->acq());
			}
		}

		template <class Tx_> requires std::is_const_v<PayloadType_> &&
			std::is_same_v<std::add_const_t<Tx_>, PayloadType_>
		SharedMemoryReference(_In_ cref<SharedMemoryReference<Tx_>> other_) :
			SharedMemoryReference() {

			if (not other_.empty()) {
				*this = std::move(other_._ctrlBlock->acq());
			}
		}

		constexpr SharedMemoryReference(_Inout_ this_type&& other_) noexcept :
			_ctrlBlock(std::exchange(other_._ctrlBlock, nullptr)),
			_packed(std::exchange(other_._packed, 0)) {}

		template <class Fty_> requires IsSmrPointerCompatible<Fty_, PayloadType_>
		SharedMemoryReference(_Inout_ mref<SharedMemoryReference<Fty_>> other_) noexcept :
			_ctrlBlock(_void_cast<ctrl_block_type>(std::exchange(other_._ctrlBlock, nullptr))),
			_packed(std::exchange(other_._packed, 0)) {}

	protected:
		template <class Fty_> requires IsSmrBiPointerCompatible<Fty_, PayloadType_> &&
			(not IsSmrPointerCompatible<Fty_, PayloadType_>)
		explicit SharedMemoryReference(_Inout_ mref<SharedMemoryReference<Fty_>> other_) noexcept :
			_ctrlBlock(_void_cast<ctrl_block_type>(std::exchange(other_._ctrlBlock, nullptr))),
			_packed(std::exchange(other_._packed, 0)) {}

	public:
		~SharedMemoryReference() {
			if (_ctrlBlock != nullptr) {
				_ctrlBlock->rel();
			}
		}

	public:
		ref<this_type> operator=(_In_ cref<this_type> other_) {
			if (std::addressof(other_) != this) {
				reset();
				if (not other_.empty()) {
					*this = static_cast<this_type&&>(other_._ctrlBlock->acq());
				}
			}
			return *this;
		}

		ref<this_type> operator=(_Inout_ mref<this_type> other_) noexcept {
			if (std::addressof(other_) != this) {
				std::swap(_ctrlBlock, other_._ctrlBlock);
				std::swap(_packed, other_._packed);
			}
			return *this;
		}

		template <class Fty_> requires IsSmrPointerCompatible<Fty_, PayloadType_>
		ref<this_type> operator=(_Inout_ mref<SharedMemoryReference<Fty_>> other_) noexcept {
			if (static_cast<void*>(std::addressof(other_)) != this) {
				reset();
				_ctrlBlock = _void_cast<ctrl_block_type>(std::exchange(other_._ctrlBlock, nullptr));
				_packed = std::exchange(other_._packed, 0);
			}
			return *this;
		}

	public:
		void swap(ref<this_type> other_) noexcept {

			if (std::addressof(other_) == this) {
				return;
			}

			std::swap(_ctrlBlock, other_._ctrlBlock);
			std::swap(_packed, other_._packed);
		}

	public:
		template <class Fty_> requires IsSmrBiPointerCompatible<PayloadType_, Fty_>
		[[nodiscard]] SharedMemoryReference<Fty_> into() {
			static_assert(sizeof(Fty_) > 0uLL, "Requires complete type for casting.");
			return SharedMemoryReference<Fty_> { std::move(*this) };
		}

	private:
		ptr<ctrl_block_type> _ctrlBlock;
		detail::packed_type _packed;

	public:
		/**
		 * Will return the snapshot reference count
		 *
		 * @author Julius
		 * @date 15.11.2021
		 *
		 * @returns The counts of references.
		 */
		[[nodiscard]] std::uint16_t refs() const noexcept {
			return static_cast<std::uint16_t>(_packed);
		}

		[[nodiscard]] std::uint16_t ctrlRefs() const noexcept {
			if (not empty()) {
				return _ctrlBlock->refs();
			}
			return 0u;
		}

		/**
		 * Will get the stored pointer
		 *
		 * @author Julius
		 * @date 15.11.2021
		 *
		 * @returns The stored pointer or nullptr.
		 */
		[[nodiscard]] non_owning_rptr<value_type> get() const noexcept {
			return reinterpret_cast<non_owning_rptr<value_type>>(_packed >> detail::packed_shift);
		}

		/**
		 * Check whether this atomic ctrl ptr has a stored state
		 *
		 * @author Julius
		 * @date 15.11.2021
		 *
		 * @returns True is any state is present, otherwise false
		 */
		[[nodiscard]] _Success_(return == true) bool empty() const noexcept {
			return _ctrlBlock == nullptr;
		}

	public:
		template <typename Ux_ = PayloadType_> requires similar_to<Ux_, PayloadType_>
		[[nodiscard]] constexpr bool operator==(cref<SharedMemoryReference<Ux_>> other_) const noexcept {
			return _ctrlBlock == std::bit_cast<decltype(_ctrlBlock)>(other_._ctrlBlock);
		}

		[[nodiscard]] constexpr bool operator==(std::nullptr_t) const noexcept {
			return empty();
		}

		template <typename Ux_ = PayloadType_> requires similar_to<Ux_, PayloadType_>
		[[nodiscard]] constexpr bool operator!=(cref<SharedMemoryReference<Ux_>> other_) const noexcept {
			return _ctrlBlock != std::bit_cast<decltype(_ctrlBlock)>(other_._ctrlBlock);
		}

		[[nodiscard]] constexpr bool operator!=(std::nullptr_t) const noexcept {
			return not empty();
		}

	public:
		[[nodiscard]] bool operator!() const noexcept {
			return empty();
		}

		[[nodiscard]] explicit operator bool() const noexcept {
			return _ctrlBlock != nullptr;
		}

	public:
		template <typename Ty_ = value_type> requires (!std::is_void_v<Ty_>) && (!std::is_array_v<Ty_>)
		[[nodiscard]] ref<Ty_> operator*() const noexcept {
			return *get();
		}

		[[nodiscard]] non_owning_rptr<value_type> operator->() const noexcept {
			return get();
		}

	public:
		void reset() {
			if (_ctrlBlock != nullptr) {
				_ctrlBlock->rel();
			}

			_ctrlBlock = nullptr;
			_packed = 0;
		}
	};

	/**/

	template <typename Ty_, typename Tx_> requires similar_to<Ty_, Tx_>
	[[nodiscard]] constexpr bool operator<(
		cref<SharedMemoryReference<Ty_>> left_,
		cref<SharedMemoryReference<Tx_>> right_
	) {
		using left_type = decltype(left_.get());
		using right_type = decltype(right_.get());
		using common_type = std::common_type_t<left_type, right_type>;

		return std::less<common_type> {}(left_.get(), right_.get());
	}

	template <typename Ty_, typename Tx_> requires similar_to<Ty_, Tx_>
	[[nodiscard]] constexpr bool operator>(
		cref<SharedMemoryReference<Ty_>> left_,
		cref<SharedMemoryReference<Tx_>> right_
	) {
		using left_type = decltype(left_.get());
		using right_type = decltype(right_.get());
		using common_type = std::common_type_t<left_type, right_type>;

		return std::greater<common_type> {}(left_.get(), right_.get());
	}

	template <typename Ty_, typename Tx_> requires
		similar_to<Ty_, Tx_> &&
		std::three_way_comparable_with<
			decltype(SharedMemoryReference<Ty_>::get()),
			decltype(SharedMemoryReference<Tx_>::get())
		>
	[[nodiscard]] constexpr std::compare_three_way_result_t<decltype(SharedMemoryReference<Ty_>::get()), decltype(
		SharedMemoryReference<Tx_>::get())> operator<=>(
		cref<SharedMemoryReference<Ty_>> left_,
		cref<SharedMemoryReference<Tx_>> right_
	) {
		return left_.get() <=> right_.get();
	}

	/**/

	namespace detail {
		class VirtualBase {
		public:
			virtual constexpr ~VirtualBase() noexcept = default;

			virtual void destroy(mref<ptr<void>> obj_) = 0;
		};
	}

	/**/

	template <typename PayloadType_, typename DeleterType_>
	class SharedMemoryReferenceCtrlBlock final :
		public detail::VirtualBase {
	public:
		using this_type = SharedMemoryReferenceCtrlBlock<PayloadType_, DeleterType_>;

		using vty = std::remove_reference_t<PayloadType_>;
		using ivty = std::remove_const_t<std::remove_reference_t<PayloadType_>>;

		using smr_type = SharedMemoryReference<vty>;

	public:
		template <typename Type_ = vty> requires std::is_same_v<Type_, vty>
		constexpr SharedMemoryReferenceCtrlBlock() noexcept :
			detail::VirtualBase(),
			_packed(0) {
			static_assert(CompleteType<Type_>, "Prevent handling of incomplete types.");
		}

		template <typename Type_ = vty> requires std::is_same_v<Type_, vty>
		SharedMemoryReferenceCtrlBlock(_In_ mref<ptr<Type_>> payload_) :
			detail::VirtualBase(),
			_packed(0) {
			static_assert(sizeof(ivty) > 0, "Prevent handling of incomplete types.");
			this_type::store(std::move(payload_));
		}

		SharedMemoryReferenceCtrlBlock(cref<this_type>) = delete;

		SharedMemoryReferenceCtrlBlock(mref<this_type>) noexcept = delete;

		~SharedMemoryReferenceCtrlBlock() override {
			this_type::tidy();
		}

	private:
		detail::atomic_packed_type _packed;

	private:
		/**
		 * Tidy this up and release stored resource if present
		 *
		 * @author Julius
		 * @date 15.11.2021
		 */
		void tidy() noexcept {

			const auto packed = _packed.load(std::memory_order_relaxed);

			/**/
			auto* ctrlp = reinterpret_cast<ptr<ivty>>(packed >> detail::packed_shift);
			if (ctrlp == nullptr) {
				return;
			}

			// TODO: Check whether we want to pay the compile time here, while this is nearly normal behaviour ?!?
			// IM_CORE_WARN("Destructing atomic ctrl block with active store resource.");

			/**/
			this->destroy(std::move(ctrlp));
		}

		void delete_this() const {
			delete this;
		}

		START_SUPPRESS_WARNINGS

		void destroy(mref<ptr<void>> obj_) override {
			if constexpr (std::is_void_v<std::decay_t<ivty>>) {
				std::unreachable();
			} else {
				delete static_cast<ptr<ivty>>(obj_);
			}
		}

		STOP_SUPPRESS_WARNINGS

		[[nodiscard]] constexpr ptr<detail::VirtualBase> vdb() noexcept {
			return this;
		}

	public:
		[[nodiscard]] std::uint16_t refs() const noexcept {
			return static_cast<std::uint16_t>(_packed);
		}

		/**
		 * Acquire a SharedMemoryReference from this ctrl block
		 *
		 * @author Julius
		 * @date 15.11.2021
		 *
		 * @returns An atomic ctrl ptr with a possible internal state
		 */
		[[nodiscard]] smr_type acq() {

			auto packed = _packed.fetch_add(1, std::memory_order_release);

			/**/
			if ((packed >> detail::packed_shift) == 0) {
				rel();
				return smr_type {};
			}

			/**/
			return smr_type { this, packed };
		}

		/**
		 * Will decrement the reference count and release the internal stored resource if necessary
		 *
		 * @author Julius
		 * @date 15.11.2021
		 */
		void rel() {

			const auto packed = _packed.fetch_sub(1, std::memory_order_release);

			/**
			 * Check if this was last reference
			 */
			if ((packed & detail::packed_ref_mask) == 0x1) {

				auto expect = _packed.fetch_and(detail::packed_ref_mask, std::memory_order_release);
				const auto maskedPtr = expect & detail::packed_ptr_mask;

				/**
				 * Check whether another execution acquired reference in the mean time
				 */
				if ((expect & detail::packed_ref_mask) != 0) {
					/**
					 * Loop fallback strategy
					 */

					/**
					 * Restore packed state and release responsibility from this execution to other acquirer if present
					 *
					 * Releasing responsibility for releasing underlying resource will prevent starvation problem, if other execution suspend with acquired resource
					 */
					while (
						(expect & detail::packed_ref_mask) != 0 &&
						!_packed.compare_exchange_weak(
							expect,
							(expect & detail::packed_ref_mask) | maskedPtr,
							std::memory_order_release,
							std::memory_order_relaxed
						)
					) {}

				}

				/**
				 * Check whether this is last reference ( or fallback took place )
				 */
				// if (expect & detail::packed_ref_mask)
				if ((expect & detail::packed_ref_mask) == 0 && maskedPtr) {
					auto* ctrlp = reinterpret_cast<ptr<ivty>>(packed >> detail::packed_shift);

					// Prevent final override polymorphic optimization
					//  ~> otherwise will break virtual deleter overload
					vdb()->destroy(std::move(ctrlp));
					delete_this();
				}
			}
		}

		/**
		 * Will store the pointer internally
		 *
		 * @author Julius
		 * @date 15.11.2021
		 *
		 * @param ptr_ The pointer to store into this ctrl block
		 */
		void store(_In_ const ptr<vty> ptr_) {
			const auto original = reinterpret_cast<detail::packed_type>(ptr_);
			const auto packed = original << detail::packed_shift;

			::hg::assertd(
				original == (packed >> detail::packed_shift)/* "Exceeded addressable memory of shifted memory address." */
			);

			_packed.fetch_and(detail::packed_ref_mask, std::memory_order_release);
			_packed.fetch_or(packed, std::memory_order_release);
		}

		/**
		 * Will pre-increment the reference counter and then store the pointer internally
		 *
		 * @author Julius
		 * @date 15.11.2021
		 *
		 * @param ptr_ The pointer to store into the ctrl block
		 */
		void push(_In_ const ptr<vty> ptr_) {
			++_packed;
			store(ptr_);
		}

		/**
		 * Will try to store pointer internally and bumping reference count atomically
		 *
		 * @author Julius
		 * @date 15.11.2021
		 *
		 * @param ptr_ The pointer to store into the ctrl block
		 *
		 * @returns True if succeeded, otherwise false
		 */
		[[nodiscard]] bool try_push(_In_ const ptr<vty> ptr_) {

			const auto original = reinterpret_cast<detail::packed_type>(ptr_);
			const auto packed = (original << detail::packed_shift) | 0x1;

			::hg::assertd(
				original == (packed >> detail::packed_shift)/* "Exceeded adressable memory of shifted memory address." */
			);

			detail::packed_type expect { 0 };
			return _packed.compare_exchange_strong(
				expect,
				packed,
				std::memory_order_release,
				std::memory_order_relaxed
			);
		}
	};
}

namespace std {
	template <class Type_>
	struct hash<::hg::SharedMemoryReference<Type_>> :
		public ::std::hash<typename ::hg::SharedMemoryReference<Type_>::value_type*> {
		[[nodiscard]] size_t operator()(const ::hg::SharedMemoryReference<Type_>& value_) const noexcept {
			return static_cast<const ::std::hash<typename ::hg::SharedMemoryReference<Type_>::value_type*>&>(*this)(
				value_.get()
			);
		}
	};
}

/**/
/**/
/**/

namespace hg {
	template <typename>
	class SharedMemoryReference;

	template <typename Ty>
	using smr = SharedMemoryReference<Ty>;
}
