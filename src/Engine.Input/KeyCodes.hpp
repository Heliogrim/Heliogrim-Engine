#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::input::key {
	// SDL3 keycodes, asserted against SDLK_* in Support.Platform.Win32 (Engine.Input does not see SDL).
	constexpr u32 enter = 0x0Du;
	constexpr u32 escape = 0x1Bu;
	constexpr u32 tab = 0x09u;
	constexpr u32 space = 0x20u;
	constexpr u32 backspace = 0x08u;
	constexpr u32 del = 0x7Fu;

	constexpr u32 home = 0x4000004Au;
	constexpr u32 end = 0x4000004Du;
	constexpr u32 pageUp = 0x4000004Bu;
	constexpr u32 pageDown = 0x4000004Eu;

	constexpr u32 f6 = 0x4000003Fu;

	constexpr u32 a = 0x61u;
	constexpr u32 c = 0x63u;
	constexpr u32 v = 0x76u;
	constexpr u32 w = 0x77u;
	constexpr u32 s = 0x73u;
	constexpr u32 x = 0x78u;
	constexpr u32 y = 0x79u;
	constexpr u32 z = 0x7Au;

	constexpr u32 right = 0x4000004Fu;
	constexpr u32 left = 0x40000050u;
	constexpr u32 down = 0x40000051u;
	constexpr u32 up = 0x40000052u;

	constexpr u32 kpDivide = 0x40000054u;
	constexpr u32 kpMultiply = 0x40000055u;
	constexpr u32 kpMinus = 0x40000056u;
	constexpr u32 kpPlus = 0x40000057u;
	constexpr u32 kpEnter = 0x40000058u;
	constexpr u32 kp1 = 0x40000059u;
	constexpr u32 kp2 = 0x4000005Au;
	constexpr u32 kp3 = 0x4000005Bu;
	constexpr u32 kp4 = 0x4000005Cu;
	constexpr u32 kp5 = 0x4000005Du;
	constexpr u32 kp6 = 0x4000005Eu;
	constexpr u32 kp7 = 0x4000005Fu;
	constexpr u32 kp8 = 0x40000060u;
	constexpr u32 kp9 = 0x40000061u;
	constexpr u32 kp0 = 0x40000062u;
	constexpr u32 kpPeriod = 0x40000063u;
	constexpr u32 kpEquals = 0x40000067u;

	/**
	 * SDL3 reports Shift+S as 'S'; letter + modifier bindings compare the lowered key.
	 */
	[[nodiscard]] constexpr u32 lowerKey(const u32 key_) noexcept {
		return (key_ >= 'A' && key_ <= 'Z') ? key_ + ('a' - 'A') : key_;
	}

	static_assert(lowerKey('S') == s);
	static_assert(lowerKey('s') == s);
	static_assert(lowerKey(f6) == f6);
}

namespace hg::engine::input::mod {
	constexpr u32 shift = 0x0003u;
	constexpr u32 ctrl = 0x00C0u;
	constexpr u32 alt = 0x0300u;
	constexpr u32 num = 0x1000u;
}

namespace hg::engine::input::mouse {
	/** Left mouse button id as the router reports it. */
	constexpr u32 left = 1u;
}
