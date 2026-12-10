#include "WindowRestore.hpp"

import Engine.Common;
import Engine.Platform;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::platform;
using namespace hg;

/**/

namespace {
	[[nodiscard]] bool stripVisible(const math::ivec2 offset_, const math::ivec2 size_, std::span<const DisplayInfo> displays_) noexcept;
}

/**/

RestoredPlacement editor::ui::restorePlacement(
	ref<const WindowRecord> record_,
	std::span<const DisplayInfo> displays_
) noexcept {
	// Never measured: a normal record must not collapse the window; a maximised one still maximises.
	if (record_.size.x <= 0 || record_.size.y <= 0) {
		if (not record_.maximized) {
			return RestoredPlacement { .offset = record_.offset, .size = record_.size, .maximized = false, .apply = false };
		}

		auto seeded = RestoredPlacement { .offset = record_.offset, .size = math::ivec2 { 1280, 720 }, .maximized = true };
		if (displays_.empty()) { return seeded; }

		const auto named = std::ranges::find_if(displays_, [&](const auto& d_) { return d_.name == record_.monitor; });
		const auto primary = std::ranges::find_if(displays_, [](const auto& d_) { return d_.primary; });
		const auto& target = named != displays_.end() ? *named : primary != displays_.end() ? *primary : displays_.front();
		seeded.size = math::ivec2 { std::max(1, target.workSize.x * 4 / 5), std::max(1, target.workSize.y * 4 / 5) };
		seeded.offset = target.workOffset + (target.workSize - seeded.size) / 2;

		return seeded;
	}

	// Clamp first: a hand-edited file must not overflow the s32 arithmetic below.
	constexpr auto limit = 1 << 20;
	const auto offset = math::ivec2 { std::clamp(record_.offset.x, -limit, limit), std::clamp(record_.offset.y, -limit, limit) };
	const auto size = math::ivec2 { std::clamp(record_.size.x, 1, limit), std::clamp(record_.size.y, 1, limit) };
	auto placed = RestoredPlacement { .offset = offset, .size = size, .maximized = record_.maximized };
	if (displays_.empty()) { return placed; }

	// Same-named displays (identical models) are told apart by overlap with the window.
	const auto home = std::ranges::find_if(
		displays_,
		[&](const auto& d_) {
			return d_.name == record_.monitor && offset.x < d_.offset.x + d_.size.x &&
				d_.offset.x < offset.x + size.x && offset.y < d_.offset.y + d_.size.y &&
				d_.offset.y < offset.y + size.y;
		}
	);
	if (stripVisible(placed.offset, placed.size, displays_)) { return placed; }

	const auto primary = std::ranges::find_if(displays_, [](const auto& d_) { return d_.primary; });
	const auto& target = home != displays_.end() ? *home : primary != displays_.end() ? *primary : displays_.front();
	placed.size = math::ivec2 {
		std::min(size.x, target.workSize.x),
		std::min(size.y, target.workSize.y)
	};
	placed.offset = target.workOffset + (target.workSize - placed.size) / 2;

	return placed;
}

bool editor::ui::mergeGeometry(
	ref<WindowRecord> record_,
	ref<const GeometryUpdate> update_,
	std::span<const DisplayInfo> displays_
) noexcept {
	const auto leftMaximized = record_.maximized && not update_.maximized;
	if (not update_.maximized) {
		record_.offset = update_.offset;
		record_.size = update_.size;
	}
	record_.maximized = update_.maximized;

	// The live window decides the monitor, also while maximised.
	const auto centre = update_.offset + update_.size / 2;
	const auto hit = std::ranges::find_if(
		displays_,
		[&](const auto& d_) {
			return centre.x >= d_.offset.x && centre.y >= d_.offset.y && centre.x < d_.offset.x + d_.size.x &&
				centre.y < d_.offset.y + d_.size.y;
		}
	);
	if (hit != displays_.end()) {
		record_.monitor = hit->name;
		record_.monitorOffset = hit->offset;
		record_.monitorSize = hit->size;
		record_.monitorScale = hit->scale;
	}

	return leftMaximized;
}

/**/

namespace {
	bool stripVisible(const math::ivec2 offset_, const math::ivec2 size_, std::span<const DisplayInfo> displays_) noexcept {
		return std::ranges::any_of(
			displays_,
			[&](const auto& d_) {
				const auto left = std::max(offset_.x, d_.workOffset.x);
				const auto right = std::min(offset_.x + size_.x, d_.workOffset.x + d_.workSize.x);
				const auto top = offset_.y;
				const auto bottom = offset_.y + titleStripHeight;
				return right - left >= minVisibleWidth && top >= d_.workOffset.y && bottom <= d_.workOffset.y + d_.workSize.y;
			}
		);
	}
}
