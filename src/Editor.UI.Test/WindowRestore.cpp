#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>

import Editor.UI.View;
import Engine.Common;
import Engine.Platform;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::platform;
using namespace hg;

namespace hg::test {
	namespace {
		[[nodiscard]] DisplayInfo display(
			const StringView name_,
			const math::ivec2 offset_,
			const math::ivec2 size_,
			const bool primary_
		) {
			// A 40 px taskbar at the bottom.
			return DisplayInfo {
				.name = String { name_ },
				.offset = offset_,
				.size = size_,
				.workOffset = offset_,
				.workSize = math::ivec2 { size_.x, size_.y - 40 },
				.scale = 1.F,
				.primary = primary_
			};
		}

		[[nodiscard]] WindowRecord record(const math::ivec2 offset_, const math::ivec2 size_, const StringView monitor_, const bool maximized_ = false) {
			return WindowRecord {
				.id = String { mainWindowId },
				.offset = offset_,
				.size = size_,
				.monitor = String { monitor_ },
				.monitorOffset = math::ivec2 { 0, 0 },
				.monitorSize = math::ivec2 { 1920, 1080 },
				.monitorScale = 1.F,
				.maximized = maximized_
			};
		}
	}

	TEST(WindowRestore, UnmeasuredMaximisedRecordSeedsNormalRect) {
		const auto displays = std::array { display("A", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true) };
		const auto placed = restorePlacement(record(math::ivec2 { 0, 0 }, math::ivec2 { 0, 0 }, "A", true), displays);
		EXPECT_TRUE(placed.apply);
		EXPECT_TRUE(placed.maximized);
		// 80% of the 1920x1040 work area, centred.
		EXPECT_EQ(placed.size, (math::ivec2 { 1536, 832 }));
		EXPECT_EQ(placed.offset, (math::ivec2 { 192, 104 }));
	}

	TEST(WindowRestore, UnmeasuredNormalRecordIsNotApplied) {
		const auto displays = std::array { display("A", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true) };
		const auto placed = restorePlacement(record(math::ivec2 { 0, 0 }, math::ivec2 { 0, 0 }, "A"), displays);
		EXPECT_FALSE(placed.apply);
	}

	TEST(WindowRestore, VisibleWindowKeepsRect) {
		const auto displays = std::array { display("A", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true) };
		const auto placed = restorePlacement(record(math::ivec2 { 100, 80 }, math::ivec2 { 800, 600 }, "A"), displays);
		EXPECT_EQ(placed.offset, (math::ivec2 { 100, 80 }));
		EXPECT_EQ(placed.size, (math::ivec2 { 800, 600 }));
		EXPECT_FALSE(placed.maximized);
	}

	TEST(WindowRestore, DisplayGoneClampsToMain) {
		const auto displays = std::array { display("A", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true) };
		// Recorded on a second monitor right of the primary, which is gone.
		const auto placed = restorePlacement(record(math::ivec2 { 2200, 100 }, math::ivec2 { 800, 600 }, "B"), displays);
		EXPECT_EQ(placed.size, (math::ivec2 { 800, 600 }));
		EXPECT_EQ(placed.offset, (math::ivec2 { 560, 220 }));
	}

	TEST(WindowRestore, OnlyBottomEdgeVisibleClamps) {
		const auto displays = std::array { display("A", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true) };
		// The title strip is above the work area, only the bottom edge reaches in.
		const auto placed = restorePlacement(record(math::ivec2 { 100, -590 }, math::ivec2 { 800, 600 }, "A"), displays);
		EXPECT_EQ(placed.offset, (math::ivec2 { 560, 220 }));
	}

	TEST(WindowRestore, OversizeClampedToWorkArea) {
		const auto displays = std::array { display("A", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true) };
		const auto placed = restorePlacement(record(math::ivec2 { 3000, 0 }, math::ivec2 { 4000, 3000 }, "A"), displays);
		EXPECT_EQ(placed.size, (math::ivec2 { 1920, 1040 }));
		EXPECT_EQ(placed.offset, (math::ivec2 { 0, 0 }));
	}

	TEST(WindowRestore, ExtremeValuesClampWithoutOverflow) {
		const auto displays = std::array { display("A", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true) };
		constexpr auto big = std::numeric_limits<int>::max();
		constexpr auto small = std::numeric_limits<int>::min();
		for (const auto offset : { math::ivec2 { big, big }, math::ivec2 { small, small } }) {
			const auto placed = restorePlacement(record(offset, math::ivec2 { big, big }, "A"), displays);
			EXPECT_EQ(placed.size, (math::ivec2 { 1920, 1040 }));
			EXPECT_EQ(placed.offset, (math::ivec2 { 0, 0 }));
		}
	}

	TEST(WindowRestore, RecordKeepsOriginalMonitor) {
		const auto displays = std::array { display("A", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true) };
		auto stored = record(math::ivec2 { 2200, 100 }, math::ivec2 { 800, 600 }, "B");
		const auto copy = stored;
		const auto placed = restorePlacement(stored, displays);
		EXPECT_NE(placed.offset, stored.offset);
		EXPECT_EQ(stored.offset, copy.offset);
		EXPECT_EQ(stored.size, copy.size);
		EXPECT_EQ(stored.monitor, copy.monitor);
	}

	TEST(WindowRestore, SameNamedDisplaysPickTheOverlappedOne) {
		const auto displays = std::array {
			display("Twin", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true),
			display("Twin", math::ivec2 { 1920, 0 }, math::ivec2 { 1920, 1080 }, false)
		};
		// Strip off every work area (above), so the placement is centred on the chosen display.
		const auto placed = restorePlacement(record(math::ivec2 { 2200, -500 }, math::ivec2 { 800, 600 }, "Twin"), displays);
		EXPECT_EQ(placed.offset, (math::ivec2 { 1920 + 560, 220 }));
	}

	TEST(WindowRestore, MergeKeepsNormalRectWhileMaximized) {
		const auto displays = std::array { display("A", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true) };
		auto rec = record(math::ivec2 { 100, 80 }, math::ivec2 { 800, 600 }, "A");
		const auto rerun = mergeGeometry(
			rec,
			GeometryUpdate { .offset = math::ivec2 { 0, 0 }, .size = math::ivec2 { 1920, 1040 }, .maximized = true },
			displays
		);
		EXPECT_FALSE(rerun);
		EXPECT_TRUE(rec.maximized);
		EXPECT_EQ(rec.offset, (math::ivec2 { 100, 80 }));
		EXPECT_EQ(rec.size, (math::ivec2 { 800, 600 }));
	}

	TEST(WindowRestore, MergeRerunsOnLeavingMaximized) {
		const auto displays = std::array { display("A", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true) };
		auto rec = record(math::ivec2 { 100, 80 }, math::ivec2 { 800, 600 }, "A");
		rec.maximized = true;
		const auto rerun = mergeGeometry(
			rec,
			GeometryUpdate { .offset = math::ivec2 { 300, 200 }, .size = math::ivec2 { 640, 480 }, .maximized = false },
			displays
		);
		EXPECT_TRUE(rerun);
		EXPECT_FALSE(rec.maximized);
		EXPECT_EQ(rec.offset, (math::ivec2 { 300, 200 }));
		EXPECT_EQ(rec.monitor, "A");
	}

	TEST(WindowRestore, VisibleOnOtherNamedDisplayKeepsRect) {
		const auto displays = std::array {
			display("A", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true),
			display("B", math::ivec2 { 1920, 0 }, math::ivec2 { 1920, 1080 }, false)
		};
		const auto placed = restorePlacement(record(math::ivec2 { 2200, 100 }, math::ivec2 { 800, 600 }, "Gone"), displays);
		EXPECT_EQ(placed.offset, (math::ivec2 { 2200, 100 }));
	}

	TEST(WindowRestore, SeedWhileMaximizedLeavesNormalRectUnset) {
		const auto displays = std::array { display("A", math::ivec2 { 0, 0 }, math::ivec2 { 1920, 1080 }, true) };
		auto rec = WindowRecord { .id = String { mainWindowId } };
		mergeGeometry(
			rec,
			GeometryUpdate { .offset = math::ivec2 { 0, 0 }, .size = math::ivec2 { 1920, 1040 }, .maximized = true },
			displays
		);
		EXPECT_TRUE(rec.maximized);
		EXPECT_EQ(rec.size, (math::ivec2 { 0, 0 }));
		EXPECT_EQ(rec.monitor, "A");
	}
}
