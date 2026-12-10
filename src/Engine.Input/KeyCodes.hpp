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

	constexpr u32 f6 = 0x4000003Fu;

	constexpr u32 w = 0x77u;
	constexpr u32 s = 0x73u;

	constexpr u32 right = 0x4000004Fu;
	constexpr u32 left = 0x40000050u;
	constexpr u32 down = 0x40000051u;
	constexpr u32 up = 0x40000052u;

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
}

namespace hg::engine::input::mouse {
	/** Left mouse button id as the router reports it. */
	constexpr u32 left = 1u;
}
