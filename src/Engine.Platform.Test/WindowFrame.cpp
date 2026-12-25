#include <gtest/gtest.h>

/**/

import Engine.Common;
import Engine.Platform;
import std;

using namespace hg::engine::platform;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr auto border = 8;

		[[nodiscard]] WindowDragAreas headerAreas();

		[[nodiscard]] WindowFrameHit hit(const s32 x_, const s32 y_, const s32 border_ = border);
	}

	TEST(WindowFrame, EmptyHeaderDrags) {
		EXPECT_EQ(hit(500, 20), WindowFrameHit::eDrag);
		EXPECT_EQ(hit(500, 37), WindowFrameHit::eDrag);
		EXPECT_EQ(hit(500, 38), WindowFrameHit::eClient);
	}

	TEST(WindowFrame, ControlsDoNotDrag) {
		EXPECT_EQ(hit(100, 20), WindowFrameHit::eClient);
		EXPECT_EQ(hit(199, 20), WindowFrameHit::eClient);
		EXPECT_EQ(hit(200, 20), WindowFrameHit::eDrag);
		EXPECT_EQ(hit(862, 20), WindowFrameHit::eClient);
	}

	TEST(WindowFrame, EveryEdgeAndCornerResizes) {
		EXPECT_EQ(hit(500, 0), WindowFrameHit::eTop);
		EXPECT_EQ(hit(500, 7), WindowFrameHit::eTop);
		EXPECT_EQ(hit(500, 8), WindowFrameHit::eDrag);
		EXPECT_EQ(hit(0, 300), WindowFrameHit::eLeft);
		EXPECT_EQ(hit(999, 300), WindowFrameHit::eRight);
		EXPECT_EQ(hit(500, 599), WindowFrameHit::eBottom);
		EXPECT_EQ(hit(0, 0), WindowFrameHit::eTopLeft);
		EXPECT_EQ(hit(15, 0), WindowFrameHit::eTopLeft);
		EXPECT_EQ(hit(16, 0), WindowFrameHit::eTop);
		EXPECT_EQ(hit(0, 15), WindowFrameHit::eTopLeft);
		EXPECT_EQ(hit(999, 0), WindowFrameHit::eTopRight);
		EXPECT_EQ(hit(0, 599), WindowFrameHit::eBottomLeft);
		EXPECT_EQ(hit(999, 599), WindowFrameHit::eBottomRight);

		EXPECT_EQ(hit(984, 0), WindowFrameHit::eTopRight);
		EXPECT_EQ(hit(983, 0), WindowFrameHit::eTop);
		EXPECT_EQ(hit(999, 15), WindowFrameHit::eTopRight);
		EXPECT_EQ(hit(999, 16), WindowFrameHit::eRight);
		EXPECT_EQ(hit(0, 16), WindowFrameHit::eLeft);
		EXPECT_EQ(hit(0, 584), WindowFrameHit::eBottomLeft);
		EXPECT_EQ(hit(0, 583), WindowFrameHit::eLeft);
		EXPECT_EQ(hit(15, 599), WindowFrameHit::eBottomLeft);
		EXPECT_EQ(hit(16, 599), WindowFrameHit::eBottom);
		EXPECT_EQ(hit(999, 584), WindowFrameHit::eBottomRight);
		EXPECT_EQ(hit(999, 583), WindowFrameHit::eRight);
		EXPECT_EQ(hit(984, 599), WindowFrameHit::eBottomRight);
		EXPECT_EQ(hit(983, 599), WindowFrameHit::eBottom);

		EXPECT_EQ(hit(7, 300), WindowFrameHit::eLeft);
		EXPECT_EQ(hit(8, 300), WindowFrameHit::eClient);
		EXPECT_EQ(hit(992, 300), WindowFrameHit::eRight);
		EXPECT_EQ(hit(991, 300), WindowFrameHit::eClient);
		EXPECT_EQ(hit(500, 592), WindowFrameHit::eBottom);
		EXPECT_EQ(hit(500, 591), WindowFrameHit::eClient);
	}

	TEST(WindowFrame, EdgeWinsOverControl) {
		EXPECT_EQ(hit(900, 3), WindowFrameHit::eTop);
	}

	TEST(WindowFrame, MaximizedHasNoEdges) {
		EXPECT_EQ(hit(900, 0, 0), WindowFrameHit::eClient);
		EXPECT_EQ(hit(999, 0, 0), WindowFrameHit::eClient);
		EXPECT_EQ(hit(500, 0, 0), WindowFrameHit::eDrag);
		EXPECT_EQ(hit(0, 300, 0), WindowFrameHit::eClient);
		EXPECT_EQ(hit(1000, 300, 0), WindowFrameHit::eClient);
		EXPECT_EQ(hit(500, -1, 0), WindowFrameHit::eClient);
		EXPECT_EQ(hit(-1, 300, 0), WindowFrameHit::eClient);
		EXPECT_EQ(hit(500, 600, 0), WindowFrameHit::eClient);
	}

	TEST(WindowFrame, EmptyBandNeverDrags) {
		const auto size = math::ivec2 { 1000, 600 };
		EXPECT_EQ(hitWindowFrame(math::ivec2 { 500, 20 }, size, border, {}), WindowFrameHit::eClient);
		EXPECT_EQ(hitWindowFrame(math::ivec2 { 500, 0 }, size, border, {}), WindowFrameHit::eTop);
	}

	TEST(WindowFrame, AreasCompareByValue) {
		const auto areas = headerAreas();
		EXPECT_TRUE(areas == headerAreas());

		auto changedBand = headerAreas();
		changedBand.band.height = 40;
		EXPECT_FALSE(areas == changedBand);

		auto changedHole = headerAreas();
		changedHole.holes[1].offsetX = 861;
		EXPECT_FALSE(areas == changedHole);

		auto missingHole = headerAreas();
		missingHole.holes.pop_back();
		EXPECT_FALSE(areas == missingHole);
	}

	/**/

	namespace {
		WindowDragAreas headerAreas() {
			auto areas = WindowDragAreas {};
			areas.band = math::Extent2i32 { 1000, 38, 0, 0 };
			areas.holes.emplace_back(200, 38, 0, 0);
			areas.holes.emplace_back(138, 38, 862, 0);
			return areas;
		}

		WindowFrameHit hit(const s32 x_, const s32 y_, const s32 border_) {
			return hitWindowFrame(math::ivec2 { x_, y_ }, math::ivec2 { 1000, 600 }, border_, headerAreas());
		}
	}
}
