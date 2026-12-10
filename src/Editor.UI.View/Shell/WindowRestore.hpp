#pragma once

#include "GeometryUpdate.hpp"
#include "RestoredPlacement.hpp"
#include "ShellLayout.hpp"
#include "WindowRecord.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Platform;
import std;
#endif

namespace hg::editor::ui {
	/** Title strip that must stay reachable: at least minVisibleWidth wide, titleStripHeight tall, inside a work area. */
	inline constexpr s32 titleStripHeight = 32;
	inline constexpr s32 minVisibleWidth = 96;

	/** The record is never changed: it keeps the original monitor so a returning display restores the window. */
	[[nodiscard]] extern RestoredPlacement restorePlacement(
		ref<const WindowRecord> record_,
		std::span<const engine::platform::DisplayInfo> displays_
	) noexcept;

	/**
	 * Folds an event into the record: a maximised rect is not the window's own, the last normal rect is kept;
	 * the monitor follows the window centre. Returns true when the rule must re-run (left maximised).
	 */
	[[nodiscard]] extern bool mergeGeometry(
		ref<WindowRecord> record_,
		ref<const GeometryUpdate> update_,
		std::span<const engine::platform::DisplayInfo> displays_
	) noexcept;
}
