#pragma once

#include <array>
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
	enum class ParamKind : u8 {
		eComponent,
		eEach,
		eInbox,
		eSelf
	};

	struct ParamDecl {
		ParamKind kind;
		/** Component tag; for eInbox the tag of the message type; null for eSelf. */
		ptr<const void> type;
		/** eInbox: tag of M::component_type (counts for the match, not for access [19]). */
		ptr<const void> component;
		bool isMutable;
	};

	using InvokeFn = void (*)(ptr<const void> fn_, ptr<const ptr<void>> args_);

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

		template <typename T_>
		inline constexpr ptr<const void> tag_of = std::addressof(type_tag<std::remove_const_t<T_>>);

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
				return { ParamKind::eSelf, nullptr, nullptr, false };

			} else if constexpr (is_each_v<P_>) {
				using T = typename each_target<P_>::type;
				return { ParamKind::eEach, tag_of<T>, nullptr, not std::is_const_v<T> };

			} else if constexpr (std::is_lvalue_reference_v<P_>) {
				using U = std::remove_reference_t<P_>;
				if constexpr (std::same_as<std::remove_const_t<U>, Target> || is_each_v<std::remove_const_t<U>>) {
					return unsupportedParam<I_, P_>();
				} else if constexpr (is_inbox_v<std::remove_const_t<U>>) {
					using M = typename inbox_message<std::remove_const_t<U>>::type;
					return {
						ParamKind::eInbox,
						tag_of<M>,
						tag_of<typename M::component_type>,
						not std::is_const_v<U>
					};
				} else {
					return { ParamKind::eComponent, tag_of<U>, nullptr, not std::is_const_v<U> };
				}

			} else {
				return unsupportedParam<I_, P_>();
			}
		}

		template <typename P_>
		[[nodiscard]] constexpr decltype(auto) argAt(const ptr<void> arg_) noexcept {
			return *static_cast<ptr<std::remove_reference_t<P_>>>(arg_);
		}

		template <typename... Params_, size_t... Is_>
		[[nodiscard]] constexpr auto declsOf(std::index_sequence<Is_...>) noexcept {
			return std::array<ParamDecl, sizeof...(Params_)> { declOf<Is_, Params_>()... };
		}

		/** Component and Each tags must be unique: invoke would alias a mutable and a const reference. */
		template <size_t N_>
		[[nodiscard]] constexpr bool uniqueTags(const std::array<ParamDecl, N_>& decls_) noexcept {
			for (size_t i = 0; i < N_; ++i) {
				if (decls_[i].kind != ParamKind::eComponent && decls_[i].kind != ParamKind::eEach) {
					continue;
				}
				for (size_t j = i + 1; j < N_; ++j) {
					if ((decls_[j].kind == ParamKind::eComponent || decls_[j].kind == ParamKind::eEach) &&
						decls_[j].type == decls_[i].type) {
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
				return +[](const ptr<const void> fn_, const ptr<const ptr<void>> args_) {
					using Fn = void (*)(Params_...);
					const auto fn = reinterpret_cast<Fn>(const_cast<ptr<void>>(fn_));
					[&]<size_t... Is_>(std::index_sequence<Is_...>) {
						fn(detail::argAt<Params_>(args_[Is_])...);
					}(std::index_sequence_for<Params_...> {});
				};
			}
		}();
	};
}
