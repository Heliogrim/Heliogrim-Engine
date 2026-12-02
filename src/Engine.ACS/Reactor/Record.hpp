#pragma once

#include <cstring>
#include <span>

#include "Target.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

// Payload arguments are copied byte-wise as they are: padding inside one argument struct is copied too (P13), so
// payload tie-breaks are only total for padding-free argument structs; the gaps between arguments are zeroed here.

namespace hg::engine::acs {
	enum class MessageId : u16 {};

	/** Not a table id: the table is full at this many entries. */
	inline constexpr auto unresolvedMessage = MessageId { 0xffffu };

	/**
	 * Plain data, no pointers [30].
	 */
	struct RecordHeader {
		Target subject;
		/** Sender's key [42, D7 owner 2026-12-02]: sort tie-break by uid, resolvable for reply-to. */
		Target source;
		/** Leading key of [10]; 0 if none. */
		u64 key;
		/** Per source, per stage. */
		u32 counter;
		MessageId message;
		/** Which one of a repeated type [18]; 0 otherwise. */
		u16 component;
		/** Payload bytes after the header. */
		u16 size;
	};

	static_assert(sizeof(RecordHeader) == 56uLL);

	struct Sender {
		Target source;
		u32 counter = 0u;
		u64 key = 0u;
	};

	/**
	 * Layout of an argument list: each argument at its own alignment, in declaration order.
	 */
	template <typename... Args_>
	struct PayloadLayout {
		constexpr static u32 count = sizeof...(Args_);

		Array<u32, count> offsets {};
		u32 size = 0u;
		u32 align = 1u;
	};

	template <typename... Args_>
	[[nodiscard]] constexpr PayloadLayout<Args_...> payloadLayout() noexcept {
		auto layout = PayloadLayout<Args_...> {};
		auto index = 0u;
		(
			[&]<typename Arg_>() {
				const auto align = static_cast<u32>(alignof(Arg_));
				layout.size = (layout.size + align - 1u) / align * align;
				layout.offsets[index++] = layout.size;
				layout.size += static_cast<u32>(sizeof(Arg_));
				layout.align = align > layout.align ? align : layout.align;
			}.template operator()<std::remove_cvref_t<Args_>>(),
			...
		);
		return layout;
	}

	/**
	 * Zero-fills the slot, then copies the arguments in; the gaps stay zero so payload bytes compare totally (D1).
	 */
	template <typename... Args_>
	void packPayload(const std::span<std::byte> slot_, ref<const Args_>... args_) noexcept {
		constexpr auto layout = payloadLayout<Args_...>();
		::hg::assertrt(slot_.size() >= layout.size);
		std::memset(slot_.data(), 0, slot_.size());
		auto index = 0u;
		(
			(std::memcpy(slot_.data() + layout.offsets[index++], std::addressof(args_), sizeof(Args_))),
			...
		);
	}

	/**
	 * Packs into the layout of the method's own parameter types: each given argument is converted (send(&C::m, 5) into a u8 parameter).
	 */
	template <typename C_, typename... Params_, typename... Given_>
	void packMethodPayload(void (C_::*)(Params_...), const std::span<std::byte> slot_, Given_&&... args_) noexcept {
		static_assert(sizeof...(Params_) == sizeof...(Given_), "Argument count does not match the method.");
		static_assert((std::is_convertible_v<Given_&&, Params_> && ...), "Argument is not implicitly convertible to the method's parameter.");
		// Implicit conversion only: exactly what calling the method with these arguments accepts.
		const auto convert = []<typename P_>(auto&& arg_) noexcept -> std::remove_cvref_t<P_> { return std::forward<decltype(arg_)>(arg_); };
		packPayload(slot_, convert.template operator()<Params_>(std::forward<Given_>(args_))...);
	}

	template <auto Method_, typename... Given_>
	void packPayload(const std::span<std::byte> slot_, Given_&&... args_) noexcept {
		packMethodPayload(Method_, slot_, std::forward<Given_>(args_)...);
	}
}
