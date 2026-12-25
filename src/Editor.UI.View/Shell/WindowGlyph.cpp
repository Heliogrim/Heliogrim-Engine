#include "WindowGlyph.hpp"

import Editor.UI;
import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

/**/

namespace {
	constexpr f32 stroke = 1.F;
	/** How far the rear square of the restore glyph looks out behind the front one. */
	constexpr f32 depth = 2.F;

	void strokeCross(const ptr<ReflowCommandBuffer> cmd_, const math::vec2 min_, const math::vec2 max_, ref<const engine::color> color_);
}

/**/

WindowGlyph::WindowGlyph(const WindowGlyphKind kind_) :
	InheritMeta(),
	_kind(kind_) {
	component = String { EditorUiComponentNames::windowGlyph };
}

WindowGlyph::~WindowGlyph() = default;

void WindowGlyph::render(const ptr<ReflowCommandBuffer> cmd_) {
	// Whole pixels, a fractional offset would thicken the diagonals of the cross.
	const auto min = math::vec2 { std::floor(getLayoutState().layoutOffset.x), std::floor(getLayoutState().layoutOffset.y) };
	const auto max = min + getLayoutState().layoutSize;
	const auto color = getStyleAttributes().valueOf<attr::PaintStyle::tint>();

	switch (_kind) {
		case WindowGlyphKind::eMinimize: {
			const auto y = std::floor((min.y + max.y - stroke) * 0.5F);
			cmd_->drawRect({ min.x, y }, { max.x, y + stroke }, color);
			break;
		}
		case WindowGlyphKind::eMaximize: {
			cmd_->drawRectLine(min, max, color, stroke);
			break;
		}
		case WindowGlyphKind::eRestore: {
			cmd_->drawRectLine({ min.x, min.y + depth }, { max.x - depth, max.y }, color, stroke);

			// The rear square: its top and right edge, and the two ends which run into the front square.
			cmd_->drawRect({ min.x + depth, min.y }, { max.x, min.y + stroke }, color);
			cmd_->drawRect({ max.x - stroke, min.y + stroke }, { max.x, max.y - depth }, color);
			cmd_->drawRect({ min.x + depth, min.y + stroke }, { min.x + depth + stroke, min.y + depth }, color);
			cmd_->drawRect({ max.x - depth, max.y - depth - stroke }, { max.x - stroke, max.y - depth }, color);
			break;
		}
		case WindowGlyphKind::eClose: {
			strokeCross(cmd_, min, max, color);
			break;
		}
	}
}

WindowGlyphKind WindowGlyph::kind() const noexcept {
	return _kind;
}

/**/

namespace {
	void strokeCross(const ptr<ReflowCommandBuffer> cmd_, const math::vec2 min_, const math::vec2 max_, ref<const engine::color> color_) {
		// The UI pass has no multisampling; a one pixel diagonal covers a quarter of each neighbour.
		constexpr f32 edgeCoverage = 0.25F;

		auto soft = color_;
		soft.a *= edgeCoverage;

		const auto diagonal = [&](const math::vec2 from_, const math::vec2 to_, ref<const engine::color> stroke_) {
			const auto half = math::vec2 { stroke * 0.5F, 0.F };
			cmd_->drawQuad(from_ - half, from_ + half, to_ + half, to_ - half, stroke_);
		};

		// The neighbours start one pixel further in, so they stay inside the box; first, so that the cores win where they cross.
		diagonal({ min_.x + stroke, min_.y }, { max_.x, max_.y - stroke }, soft);
		diagonal({ min_.x, min_.y + stroke }, { max_.x - stroke, max_.y }, soft);
		diagonal({ max_.x - stroke, min_.y }, { min_.x, max_.y - stroke }, soft);
		diagonal({ max_.x, min_.y + stroke }, { min_.x + stroke, max_.y }, soft);

		diagonal(min_, max_, color_);
		diagonal({ max_.x, min_.y }, { min_.x, max_.y }, color_);
	}
}
