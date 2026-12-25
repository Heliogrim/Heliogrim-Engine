#include "pch.h"

/**/

import Editor.UI.View;
import Engine.Common;
import Engine.Graphics;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		using PixelMap = std::array<std::string, 12>;

		/** Highest alpha drawn over the point. */
		[[nodiscard]] u32 alphaAt(ref<const ReflowCommandBuffer> buffer_, const math::vec2 point_);

		/** A 10 x 10 glyph and one pixel around it, one character per pixel: `#` solid, `+` soft edge, `.` empty. */
		[[nodiscard]] PixelMap draw(const WindowGlyphKind kind_, const math::vec2 shift_ = math::vec2 { 0.F });
	}

	TEST(WindowGlyph, MinimizeIsALine) {
		EXPECT_EQ(
			draw(WindowGlyphKind::eMinimize),
			(PixelMap {
				"............",
				"............",
				"............",
				"............",
				"............",
				".##########.",
				"............",
				"............",
				"............",
				"............",
				"............",
				"............"
			})
		);
	}

	TEST(WindowGlyph, MaximizeIsASquare) {
		EXPECT_EQ(
			draw(WindowGlyphKind::eMaximize),
			(PixelMap {
				"............",
				".##########.",
				".#........#.",
				".#........#.",
				".#........#.",
				".#........#.",
				".#........#.",
				".#........#.",
				".#........#.",
				".#........#.",
				".##########.",
				"............"
			})
		);
	}

	TEST(WindowGlyph, RestoreIsTwoLayeredSquares) {
		EXPECT_EQ(
			draw(WindowGlyphKind::eRestore),
			(PixelMap {
				"............",
				"...########.",
				"...#......#.",
				".########.#.",
				".#......#.#.",
				".#......#.#.",
				".#......#.#.",
				".#......#.#.",
				".#......###.",
				".#......#...",
				".########...",
				"............"
			})
		);
	}

	TEST(WindowGlyph, CloseIsACross) {
		EXPECT_EQ(
			draw(WindowGlyphKind::eClose),
			(PixelMap {
				"............",
				".#+......+#.",
				".+#+....+#+.",
				"..+#+..+#+..",
				"...+#++#+...",
				"....+##+....",
				"....+##+....",
				"...+#++#+...",
				"..+#+..+#+..",
				".+#+....+#+.",
				".#+......+#.",
				"............"
			})
		);
	}

	TEST(WindowGlyph, FractionalOffsetKeepsTheShape) {
		for (const auto kind : { WindowGlyphKind::eMinimize, WindowGlyphKind::eMaximize, WindowGlyphKind::eRestore, WindowGlyphKind::eClose }) {
			EXPECT_EQ(draw(kind, math::vec2 { 0.75F, 0.F }), draw(kind)) << static_cast<u32>(kind);
			EXPECT_EQ(draw(kind, math::vec2 { 0.F, 0.75F }), draw(kind)) << static_cast<u32>(kind);
		}
	}

	/**/

	namespace {
		u32 alphaAt(ref<const ReflowCommandBuffer> buffer_, const math::vec2 point_) {
			// Nudge the probe off exact quad diagonals, which no triangle strictly contains.
			const auto p = math::vec2 { point_.x + 1e-3F, point_.y + 7e-4F };
			const auto cross = [](const math::vec2 a_, const math::vec2 b_, const math::vec2 p_) {
				return (b_.x - a_.x) * (p_.y - a_.y) - (b_.y - a_.y) * (p_.x - a_.x);
			};

			auto alpha = 0u;
			for (const auto* capture : { &buffer_._opaque, &buffer_._alpha }) {
				for (auto i = 0uz; i + 2uz < capture->indices.size(); i += 3uz) {
					const auto& v0 = capture->vertices[capture->indices[i]];
					const auto& v1 = capture->vertices[capture->indices[i + 1uz]];
					const auto& v2 = capture->vertices[capture->indices[i + 2uz]];

					const auto a = cross(v0.position, v1.position, p);
					const auto b = cross(v1.position, v2.position, p);
					const auto c = cross(v2.position, v0.position, p);
					if ((a > 0.F && b > 0.F && c > 0.F) || (a < 0.F && b < 0.F && c < 0.F)) {
						alpha = std::max(alpha, static_cast<u32>(v0.color.w));
					}
				}
			}
			return alpha;
		}

		PixelMap draw(const WindowGlyphKind kind_, const math::vec2 shift_) {
			constexpr auto offset = math::vec2 { 18.F, 14.F };

			auto glyph = make_sptr<WindowGlyph>(kind_);
			glyph->getLayoutState().layoutOffset = offset + shift_;
			glyph->getLayoutState().layoutSize = math::vec2 { 10.F, 10.F };
			glyph->getStyleAttributes().update<attr::PaintStyle::tint>(engine::color { 200.F, 200.F, 200.F, 255.F });

			auto buffer = ReflowCommandBuffer {};
			glyph->render(&buffer);

			auto map = PixelMap {};
			for (auto y = 0uz; y < map.size(); ++y) {
				for (auto x = 0uz; x < map.size(); ++x) {
					const auto alpha = alphaAt(buffer, offset + math::vec2 { static_cast<f32>(x) - 0.5F, static_cast<f32>(y) - 0.5F });
					map[y].push_back(alpha == 255u ? '#' : alpha > 0u ? '+' : '.');
				}
			}
			return map;
		}
	}
}
