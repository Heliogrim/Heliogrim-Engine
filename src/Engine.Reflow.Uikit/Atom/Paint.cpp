#include "Paint.hpp"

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
}

Paint::Paint() :
	Paint(ReflowClassList { "[Paint]"sv }, nullptr) {}

Paint::Paint(mref<ReflowClassList> classList_, mref<SharedPtr<Widget>> parent_) :
	LeafWidget(::hg::move(classList_), ::hg::move(parent_)),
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
	const auto borderRadius = getStyleAttributes().valueOf<attr::PaintStyle::borderRadius>();
	const auto borderWidth = getStyleAttributes().valueOf<attr::PaintStyle::borderWidth>();
	const auto tint = getStyleAttributes().valueOf<attr::PaintStyle::tint>();
	auto offset = _layoutState.layoutOffset;
	auto size = _layoutState.layoutSize;

	offset.x += padding.x;
	offset.y += padding.y;

	size.x -= (padding.x + padding.z);
	size.y -= (padding.y + padding.w);

	/**/

	if (borderWidth > 0.F) {
		// shortcut: border = outer fill + inset fill, wrong under a translucent tint; C2 replaces it with a ring.
		fillRounded(cmd_, offset, size, borderRadius, getStyleAttributes().valueOf<attr::PaintStyle::borderColor>());

		const auto inset = math::vec2 { borderWidth };
		const auto innerSize = math::vec2 { std::max(size.x - inset.x * 2.F, 0.F), std::max(size.y - inset.y * 2.F, 0.F) };

		if (innerSize.x > 0.F && innerSize.y > 0.F) {
			fillRounded(
				cmd_,
				offset + inset,
				innerSize,
				math::fvec4 {
					std::max(borderRadius.x - borderWidth, 0.F), std::max(borderRadius.y - borderWidth, 0.F),
					std::max(borderRadius.z - borderWidth, 0.F), std::max(borderRadius.w - borderWidth, 0.F)
				},
				tint
			);
		}

		return;
	}

	fillRounded(cmd_, offset, size, borderRadius, tint);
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
			radius_.x,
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
			radius_.x,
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
			radius_.x,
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
}
