#pragma once

#include <concepts>
#include <cstddef>
#include <type_traits>
#include <utility>

#include "Inbox.hpp"
#include "Target.hpp"
#include "../Archetype/LayoutInfo.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	/**
	 * Identity of a reactor: the address of its function, held as a plain function pointer (the round trip is guaranteed).
	 * shortcut: identical code folding can merge identical functions, upgrade to an explicit id then.
	 */
	struct ReactorFn {
		void (*address)() = nullptr;

		template <typename Fn_>
		requires (std::is_pointer_v<Fn_> && std::is_function_v<std::remove_pointer_t<Fn_>>)
		[[nodiscard]] static ReactorFn of(const Fn_ fn_) noexcept {
			return { reinterpret_cast<void (*)()>(fn_) };
		}

		[[nodiscard]] bool operator==(const ReactorFn&) const noexcept = default;
	};

	enum class ParamKind : u8 {
		eComponent,
		eEach,
		eInbox,
		eSelf
	};

	struct ParamDecl {
		ParamKind kind;
		/** eComponent, eEach: the component; eInbox: M::component_type (counts for the match, not for access [19]); empty for eSelf. */
		ComponentTag component;
		/** eInbox: the message type; empty otherwise. */
		MessageTag message;
		bool isMutable;
	};

	/** args_ is the one erased spot: slot i holds the address of Params_[i]. */
	using InvokeFn = void (*)(ReactorFn fn_, ptr<const ptr<void>> args_);

	namespace detail {
		template <typename>
		inline constexpr bool is_each_v = false;

		template <typename T_>
		inline constexpr bool is_each_v<Each<T_>> = true;

		template <typename>
		inline constexpr bool is_inbox_v = false;

		template <typename M_>
		inline constexpr bool is_inbox_v<Inbox<M_>> = true;

		template <typename>
		struct each_target;

		template <typename T_>
		struct each_target<Each<T_>> {
			using type = T_;
		};

		template <typename>
		struct inbox_message;

		template <typename M_>
		struct inbox_message<Inbox<M_>> {
			using type = M_;
		};

		template <typename>
		inline constexpr bool always_false_v = false;

		/** Unsupported parameter I_ of type P_: the instantiation names both. */
		template <size_t I_, typename P_>
		constexpr ParamDecl unsupportedParam() noexcept {
			static_assert(always_false_v<P_>, "Unsupported reactor parameter (index is the template argument I_).");
			return {};
		}

		template <size_t I_, typename P_>
		[[nodiscard]] constexpr ParamDecl declOf() noexcept {
			if constexpr (std::same_as<P_, Target>) {
				return { ParamKind::eSelf, {}, {}, false };

			} else if constexpr (is_each_v<P_>) {
				using T = typename each_target<P_>::type;
				return { ParamKind::eEach, ComponentTag::of<T>(), {}, not std::is_const_v<T> };

			} else if constexpr (std::is_lvalue_reference_v<P_>) {
				using U = std::remove_reference_t<P_>;
				if constexpr (std::same_as<std::remove_const_t<U>, Target> || is_each_v<std::remove_const_t<U>>) {
					return unsupportedParam<I_, P_>();

				} else if constexpr (is_inbox_v<std::remove_const_t<U>>) {
					using M = typename inbox_message<std::remove_const_t<U>>::type;
					return {
						ParamKind::eInbox,
						ComponentTag::of<typename M::component_type>(),
						MessageTag::of<M>(),
						not std::is_const_v<U>
					};

				} else {
					return { ParamKind::eComponent, ComponentTag::of<U>(), {}, not std::is_const_v<U> };
				}

			} else {
				return unsupportedParam<I_, P_>();
			}
		}

		/** Slot address of Params_[i] back to the parameter (see InvokeFn). */
		template <typename P_>
		[[nodiscard]] constexpr decltype(auto) argAt(const ptr<void> arg_) noexcept {
			return *static_cast<ptr<std::remove_reference_t<P_>>>(arg_);
		}

		template <typename... Params_, size_t... Is_>
		[[nodiscard]] constexpr auto declsOf(std::index_sequence<Is_...>) noexcept {
			return Array<ParamDecl, sizeof...(Params_)> { declOf<Is_, Params_>()... };
		}

		/** Component and Each tags must be unique: invoke would alias a mutable and a const reference. */
		template <size_t N_>
		[[nodiscard]] constexpr bool uniqueTags(ref<const Array<ParamDecl, N_>> decls_) noexcept {
			for (size_t i = 0; i < N_; ++i) {
				if (decls_[i].kind != ParamKind::eComponent && decls_[i].kind != ParamKind::eEach) {
					continue;
				}

				for (size_t j = i + 1; j < N_; ++j) {
					if ((decls_[j].kind == ParamKind::eComponent || decls_[j].kind == ParamKind::eEach) &&
						decls_[j].component == decls_[i].component) {
						return false;
					}
				}
			}
			return true;
		}

		template <typename... Params_>
		inline constexpr bool hasEach_v = (is_each_v<Params_> || ...);
	}

	/**
	 * Compile-time view of a reactor function pointer. params is in parameter order; invoke is nullptr when the
	 * signature takes Each<T> (the range comes with a later plan).
	 */
	template <typename Fn_>
	struct ReactorSignature;

	template <typename... Params_>
	struct ReactorSignature<void (*)(Params_...) noexcept> {
		static_assert(
			std::is_void_v<void (*)(Params_...) noexcept>,
			"Reactor functions must not be noexcept: the signature is matched on void (*)(Params...)."
		);
	};

	template <typename... Params_>
	struct ReactorSignature<void (*)(Params_...)> {
		constexpr static auto params = detail::declsOf<Params_...>(std::index_sequence_for<Params_...> {});

		static_assert(detail::uniqueTags(params), "Reactor signature repeats a component or Each type.");

		constexpr static InvokeFn invoke = []() constexpr -> InvokeFn {
			if constexpr (detail::hasEach_v<Params_...>) {
				return nullptr;

			} else {
				return +[](const ReactorFn fn_, const ptr<const ptr<void>> args_) {
					using Fn = void (*)(Params_...);
					const auto fn = reinterpret_cast<Fn>(fn_.address);
					[&]<size_t... Is_>(std::index_sequence<Is_...>) {
						fn(detail::argAt<Params_>(args_[Is_])...);
					}(std::index_sequence_for<Params_...> {});
				};
			}
		}();
	};
}

template <>
struct std::hash<hg::engine::acs::ReactorFn> {
	[[nodiscard]] size_t operator()(const hg::engine::acs::ReactorFn& fn_) const noexcept {
		return std::hash<void (*)()> {}(fn_.address);
	}
};
