#include "Paint.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	void fillRounded(
		const ptr<ReflowCommandBuffer> cmd_,
		const math::vec2 offset_,
		const math::vec2 size_,
		const math::fvec4 radius_,
		ref<const engine::color> color_
	);

	void strokeRounded(
		const ptr<ReflowCommandBuffer> cmd_,
		const math::vec2 offset_,
		const math::vec2 size_,
		const math::fvec4 radius_,
		const f32 width_,
		ref<const engine::color> color_
	);

	void strokeArc(
		const ptr<ReflowCommandBuffer> cmd_,
		const math::vec2 centre_,
		const f32 innerRadius_,
		const f32 outerRadius_,
		const f32 fromTheta_,
		const f32 toTheta_,
		ref<const engine::color> color_
	);

	void fillBar(
		const ptr<ReflowCommandBuffer> cmd_,
		const math::vec2 offset_,
		const math::vec2 size_,
		const math::fvec4 radius_,
		const f32 width_,
		ref<const engine::color> color_
	);

	[[nodiscard]] math::fvec4 insetRadius(const math::fvec4 radius_, const f32 by_) noexcept;
}

Paint::Paint() :
	Paint(ReflowClassList { "[Paint]"sv }, nullptr) {}

Paint::Paint(mref<ReflowClassList> classList_, mref<SharedPtr<Widget>> parent_) :
	InheritMeta(::hg::move(classList_), ::hg::move(parent_)),
	Atom(
		{},
		{
			BoxLayoutAttributes {
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				1.F, 1.F,
				/**/
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				1.F, 1.F,
				/**/
				Padding {},
				ReflowPlacement::eMiddleCenter
			}
		},
		{ PaintStyleAttributes {} }
	) {
	bindAttributeOwner(this);
}

Paint::~Paint() = default;

string Paint::getTag() const noexcept {
	return std::format(R"(Paint <{:#x}>)", reinterpret_cast<u64>(this));
}

void Paint::render(const ptr<ReflowCommandBuffer> cmd_) {

	const auto padding = getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
	auto borderRadius = getStyleAttributes().valueOf<attr::PaintStyle::borderRadius>();
	const auto borderWidth = getStyleAttributes().valueOf<attr::PaintStyle::borderWidth>();
	const auto tint = getStyleAttributes().valueOf<attr::PaintStyle::tint>();
	auto offset = _layoutState.layoutOffset;
	auto size = _layoutState.layoutSize;

	const auto& style = getStyleAttributes();
	const auto ringWidth = style.valueOf<attr::PaintStyle::ringWidth>();
	const auto barWidth = std::min(style.valueOf<attr::PaintStyle::barWidth>(), _layoutState.layoutSize.x - (padding.x + padding.z));

	offset.x += padding.x;
	offset.y += padding.y;

	size.x -= (padding.x + padding.z);
	size.y -= (padding.y + padding.w);

	if (size.x <= 0.F || size.y <= 0.F) {
		return;
	}

	borderRadius = math::fvec4 {
		std::min(borderRadius.x, std::min(size.x, size.y) * 0.5F), std::min(borderRadius.y, std::min(size.x, size.y) * 0.5F),
		std::min(borderRadius.z, std::min(size.x, size.y) * 0.5F), std::min(borderRadius.w, std::min(size.x, size.y) * 0.5F)
	};

	/**/

	if (ringWidth > 0.F) {
		// CSS spread: the ring lies outside the box, square corners stay square.
		const auto outer = [ringWidth](const f32 r_) { return r_ > 0.F ? r_ + ringWidth : 0.F; };
		strokeRounded(
			cmd_, offset - math::vec2 { ringWidth }, size + math::vec2 { 2.F * ringWidth },
			math::fvec4 { outer(borderRadius.x), outer(borderRadius.y), outer(borderRadius.z), outer(borderRadius.w) },
			ringWidth, style.valueOf<attr::PaintStyle::ringColor>()
		);
	}

	if (borderWidth > 0.F) {
		const auto innerSize = size - math::vec2 { borderWidth * 2.F };
		if (innerSize.x > 0.F && innerSize.y > 0.F) {
			fillRounded(cmd_, offset + math::vec2 { borderWidth }, innerSize, insetRadius(borderRadius, borderWidth), tint);
		}

		strokeRounded(
			cmd_, offset, size, borderRadius, borderWidth, getStyleAttributes().valueOf<attr::PaintStyle::borderColor>()
		);

	} else {
		fillRounded(cmd_, offset, size, borderRadius, tint);
	}

	if (barWidth > 0.F) {
		fillBar(cmd_, offset, size, borderRadius, barWidth, style.valueOf<attr::PaintStyle::barColor>());
	}
}

void Paint::cascadeContextChange(bool invalidate_) {
	const AttributeBatch batch { *this };

	if (getEffectiveProvisioner() != None) {
		theming::resolveStyle<PaintStyleAttributes, attr::PaintStyle::tint, attr::PaintStyle::borderRadius>(
			getEffectiveProvisioner()->getContext(),
			_staticClassList,
			{},
			theming::StyleRule<PaintStyleAttributes> {},
			getStyleAttributes()
		);
	}

	/**/

	Widget::cascadeContextChange(invalidate_);
}

PrefetchSizing Paint::prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const {

	const auto& box = getLayoutAttributes();

	return algorithm::prefetch(
		axis_,
		{
			.mainAxis = ReflowAxis::eXAxis,
			.min = algorithm::unitAbsMin(box.valueOf<attr::BoxLayout::minWidth>(), box.valueOf<attr::BoxLayout::minHeight>()),
			.max = algorithm::unitAbsMax(box.valueOf<attr::BoxLayout::maxWidth>(), box.valueOf<attr::BoxLayout::maxHeight>()),
			.gapping = { 0.F, 0.F },
			.padding = box.valueOf<attr::BoxLayout::padding>()
		},
		children()
	);
}

PassPrefetchSizing Paint::passPrefetchSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) const {

	const auto& box = getLayoutAttributes();
	return {
		algorithm::nextUnit(
			box.valueOf<attr::BoxLayout::minWidth>(),
			box.valueOf<attr::BoxLayout::minHeight>(),
			passState_.referenceSize,
			passState_.prefetchMinSize
		),
		math::compMax(
			algorithm::nextUnit(
				box.valueOf<attr::BoxLayout::minWidth>(),
				box.valueOf<attr::BoxLayout::minHeight>(),
				passState_.referenceSize,
				passState_.prefetchSize
			),
			passState_.prefetchSize
		),
		algorithm::nextUnit(
			box.valueOf<attr::BoxLayout::maxWidth>(),
			box.valueOf<attr::BoxLayout::maxHeight>(),
			passState_.referenceSize,
			algorithm::unitAbsMax(
				box.valueOf<attr::BoxLayout::maxWidth>(),
				box.valueOf<attr::BoxLayout::maxHeight>()
			)
		)
	};
}

math::fvec2 Paint::getShrinkFactor() const noexcept {
	return {
		getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(),
		getLayoutAttributes().valueOf<attr::BoxLayout::heightShrink>()
	};
}

math::fvec2 Paint::getGrowFactor() const noexcept {
	return {
		getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(),
		getLayoutAttributes().valueOf<attr::BoxLayout::heightGrow>()
	};
}

/**/

namespace {
	void fillRounded(
		const ptr<ReflowCommandBuffer> cmd_,
		const math::vec2 offset_,
		const math::vec2 size_,
		const math::fvec4 radius_,
		ref<const engine::color> color_
	) {
		if (radius_.allZero()) {
			cmd_->drawRect(offset_, offset_ + size_, color_);
			return;
		}

		/**/

		const auto innerMin = offset_ + math::fvec2 {
			std::max(radius_.x, radius_.w), std::max(radius_.x, radius_.y)
		};
		const auto innerMax = offset_ + size_ - math::fvec2 {
			std::max(radius_.z, radius_.y), std::max(radius_.z, radius_.w)
		};

		cmd_->drawRect(innerMin, innerMax, color_);

		// Top-Left Corner
		cmd_->drawArc(
			offset_ + math::fvec2 { radius_.x },
			radius_.x,
			1.F * math::pi,
			1.5F * math::pi,
			color_
		);

		cmd_->drawRect(
			math::fvec2 { offset_.x + radius_.x, offset_.y },
			math::fvec2 { offset_.x + size_.x - radius_.y, offset_.y + std::max(radius_.x, radius_.y) },
			color_
		);

		// Top-Right Corner
		cmd_->drawArc(
			offset_ + math::fvec2 { size_.x - radius_.y, radius_.y },
			radius_.y,
			1.5F * math::pi,
			2.F * math::pi,
			color_
		);

		cmd_->drawRect(
			math::fvec2 { offset_.x + size_.x - std::max(radius_.y, radius_.z), offset_.y + radius_.y },
			math::fvec2 { offset_.x + size_.x, offset_.y + size_.y - radius_.z },
			color_
		);

		// Bottom-Right Corner
		cmd_->drawArc(
			offset_ + size_ - math::fvec2 { radius_.z },
			radius_.z,
			0.F * math::pi,
			0.5F * math::pi,
			color_
		);

		cmd_->drawRect(
			math::fvec2 { offset_.x + radius_.w, offset_.y + size_.y - std::max(radius_.w, radius_.z) },
			math::fvec2 { offset_.x + size_.x - radius_.z, offset_.y + size_.y },
			color_
		);

		// Bottom-Left Corner
		cmd_->drawArc(
			offset_ + math::fvec2 { radius_.w, size_.y - radius_.w },
			radius_.w,
			0.5F * math::pi,
			1.F * math::pi,
			color_
		);

		cmd_->drawRect(
			math::fvec2 { offset_.x, offset_.y + radius_.x },
			math::fvec2 { offset_.x + std::max(radius_.x, radius_.w), offset_.y + size_.y - radius_.w },
			color_
		);
	}

	void strokeRounded(
		const ptr<ReflowCommandBuffer> cmd_,
		const math::vec2 offset_,
		const math::vec2 size_,
		const math::fvec4 radius_,
		const f32 width_,
		ref<const engine::color> color_
	) {
		// A ring at least as wide as half the box covers all of it.
		if (width_ * 2.F >= std::min(size_.x, size_.y)) {
			fillRounded(cmd_, offset_, size_, radius_, color_);
			return;
		}

		/**/

		const auto w = width_;
		const auto end = offset_ + size_;

		// Corner box edge length: a corner with r < w is square (w x w).
		const auto box = [w](const f32 r_) { return r_ >= w ? r_ : w; };
		const auto kx = box(radius_.x);
		const auto ky = box(radius_.y);
		const auto kz = box(radius_.z);
		const auto kw = box(radius_.w);

		cmd_->drawRect({ offset_.x + kx, offset_.y }, { end.x - ky, offset_.y + w }, color_);
		cmd_->drawRect({ offset_.x + kw, end.y - w }, { end.x - kz, end.y }, color_);
		cmd_->drawRect({ offset_.x, offset_.y + kx }, { offset_.x + w, end.y - kw }, color_);
		cmd_->drawRect({ end.x - w, offset_.y + ky }, { end.x, end.y - kz }, color_);

		const auto corner = [&](const math::vec2 box_, const math::vec2 centre_, const f32 r_, const f32 from_) {
			if (r_ >= w) {
				strokeArc(cmd_, centre_, r_ - w, r_, from_ * math::pi, (from_ + 0.5F) * math::pi, color_);

			} else {
				cmd_->drawRect(box_, box_ + math::vec2 { w }, color_);
			}
		};

		corner(offset_, offset_ + math::vec2 { radius_.x }, radius_.x, 1.F);
		corner({ end.x - w, offset_.y }, { end.x - radius_.y, offset_.y + radius_.y }, radius_.y, 1.5F);
		corner(end - math::vec2 { w }, end - math::vec2 { radius_.z }, radius_.z, 0.F);
		corner({ offset_.x, end.y - w }, { offset_.x + radius_.w, end.y - radius_.w }, radius_.w, 0.5F);
	}

	void strokeArc(
		const ptr<ReflowCommandBuffer> cmd_,
		const math::vec2 centre_,
		const f32 innerRadius_,
		const f32 outerRadius_,
		const f32 fromTheta_,
		const f32 toTheta_,
		ref<const engine::color> color_
	) {
		// shortcut: segments follow the inner radius so the inner chords match the tint fan drawn by drawArc and the outer edge stays
		// inscribed, upgrade when the outer edge needs a smoother curve than the inner.
		const auto basis = innerRadius_ > 0.F ? innerRadius_ : outerRadius_;
		const auto segments = math::clamp(static_cast<u32>(basis * (toTheta_ - fromTheta_) * 0.5F), 3u, 50u);
		const auto step = (toTheta_ - fromTheta_) / static_cast<f32>(segments);

		for (u32 i = 0u; i < segments; ++i) {
			const auto t0 = fromTheta_ + static_cast<f32>(i) * step;
			const auto t1 = std::min(fromTheta_ + static_cast<f32>(i + 1u) * step, toTheta_);
			const auto d0 = math::vec2 { math::cosf(t0), math::sinf(t0) };
			const auto d1 = math::vec2 { math::cosf(t1), math::sinf(t1) };

			cmd_->drawQuad(
				centre_ + d0 * innerRadius_, centre_ + d0 * outerRadius_,
				centre_ + d1 * outerRadius_, centre_ + d1 * innerRadius_,
				color_
			);
		}
	}

	void fillBar(
		const ptr<ReflowCommandBuffer> cmd_,
		const math::vec2 offset_,
		const math::vec2 size_,
		const math::fvec4 radius_,
		const f32 width_,
		ref<const engine::color> color_
	) {
		// CSS `inset w 0`: the strip x in [0, w] clipped by the left corner curves.
		cmd_->drawRect(
			{ offset_.x, offset_.y + radius_.x }, { offset_.x + width_, offset_.y + size_.y - radius_.w }, color_
		);

		const auto corner = [&](const f32 r_, const f32 sy_) {
			if (r_ <= 0.F) {
				return;
			}

			const auto centre = math::vec2 { offset_.x + r_, sy_ > 0.F ? offset_.y + r_ : offset_.y + size_.y - r_ };
			const auto apex = math::vec2 { offset_.x + width_, centre.y };
			const auto from = width_ < r_ ? 2.F * math::pi - std::acos((width_ - r_) / r_) : 1.5F * math::pi;
			const auto segments = math::clamp(static_cast<u32>(r_ * (from - math::pi) * 0.5F), 3u, 50u);
			const auto step = (math::pi - from) / static_cast<f32>(segments);
			const auto at = [&](const f32 t_) { return centre + math::vec2 { math::cosf(t_), sy_ * math::sinf(t_) } * r_; };

			// drawTriangle is a stub, so a degenerate quad stands in.
			const auto tri = [&](const math::vec2 a_, const math::vec2 b_, const math::vec2 c_) { cmd_->drawQuad(a_, b_, c_, c_, color_); };

			// Convex fan around the strip edge at the corner centre height.
			if (width_ >= r_) {
				tri(apex, { offset_.x + width_, centre.y - sy_ * r_ }, at(from));
			}

			for (u32 i = 0u; i < segments; ++i) {
				tri(apex, at(from + static_cast<f32>(i) * step), at(from + static_cast<f32>(i + 1u) * step));
			}
		};

		corner(radius_.x, 1.F);
		corner(radius_.w, -1.F);
	}

	math::fvec4 insetRadius(const math::fvec4 radius_, const f32 by_) noexcept {
		return {
			std::max(radius_.x - by_, 0.F), std::max(radius_.y - by_, 0.F),
			std::max(radius_.z - by_, 0.F), std::max(radius_.w - by_, 0.F)
		};
	}
}
