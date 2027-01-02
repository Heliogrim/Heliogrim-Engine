#include "DirectionDial.hpp"

#include "DirectionMapping.hpp"
#include "DirectionPoint.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/Text.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	// Both are parts of the radius, as the mockup of the properties panel has them
	constexpr auto horizonRatio = 9.F / 28.F;
	constexpr auto letterRatio = 0.77F;

	// Parts of the width of the dot
	constexpr auto headLengthRatio = 0.75F;
	constexpr auto headWidthRatio = 0.7F;

	constexpr auto horizonPieces = 48u;

	[[nodiscard]] math::fvec2 middleOf(ref<const Widget> widget_) noexcept;

	// Lets the surface take the style of another component
	void wear(ref<uikit::Surface> surface_, const StringView component_);
}

uikit::DirectionDial::DirectionDial() :
	InheritMeta(ReflowClassList { UikitComponentNames::directionGlobe }),
	_angles(0.),
	_mixed(false),
	_shown(true),
	_face(),
	_grid(),
	_needle(),
	_dot(),
	_letter() {}

uikit::DirectionDial::~DirectionDial() = default;

string uikit::DirectionDial::getTag() const noexcept {
	return std::format(R"(DirectionDial <{:#x}>)", reinterpret_cast<u64>(this));
}

void uikit::DirectionDial::build() {

	_face = makeStateSurface(UikitComponentNames::directionGlobeFace);
	_grid = makeStateSurface(UikitComponentNames::directionGlobeGrid);
	_needle = makeStateSurface(UikitComponentNames::directionGlobeNeedle);
	_dot = makeStateSurface(UikitComponentNames::directionGlobeDot);
	_letter = make_sptr<Text>(ReflowClassList { UikitComponentNames::directionGlobeLabel }, nullptr);
	_letter->setText("N");

	addChild(_face);
	addChild(_grid);
	addChild(_needle);
	addChild(_dot);
	addChild(_letter);
	restyleMarks();
}

void uikit::DirectionDial::setAngles(ref<const math::dvec2> angles_) {

	// A NaN set again is no change
	const auto same = [](const f64 left_, const f64 right_) {
		return left_ == right_ || (std::isnan(left_) && std::isnan(right_));
	};

	if (same(_angles.x, angles_.x) && same(_angles.y, angles_.y)) {
		return;
	}

	_angles = angles_;
	restyleMarks();
	markAsPending(true, true);
}

math::dvec2 uikit::DirectionDial::angles() const noexcept {
	return _angles;
}

void uikit::DirectionDial::setMixed(const bool mixed_) {

	if (_mixed == mixed_) {
		return;
	}

	_mixed = mixed_;
	restyleMarks();
	markAsPending(true, true);
}

void uikit::DirectionDial::setShown(const bool shown_) {

	if (_shown == shown_) {
		return;
	}

	_shown = shown_;
	markAsPending(false, true);
}

f32 uikit::DirectionDial::radius() const noexcept {
	return _face->getLayoutState().layoutSize.x * 0.5F;
}

sptr<uikit::Surface> uikit::DirectionDial::face() const noexcept {
	return _face;
}

void uikit::DirectionDial::onStyleStatesChanged() {
	Stack::onStyleStatesChanged();

	// A Stack does not tell its children
	for (const auto& child : *children()) {
		child->onStyleStatesChanged();
	}
}

void uikit::DirectionDial::applyLayout(ref<ReflowState> state_) {

	const auto& layout = getLayoutAttributes();
	const auto innerOffset = layout::outerToInnerOffset(layout, getLayoutState().layoutOffset);
	const auto centre = innerOffset + layout::outerToInnerSize(layout, getLayoutState().layoutSize) * 0.5F;

	const auto place = [&state_](ref<const sptr<Widget>> child_, const math::fvec2 middle_) {
		const auto size = child_->getLayoutState().computeSize;
		const auto childState = state_.getStateOf(child_);
		childState->layoutOffset = middle_ - size * 0.5F;
		childState->layoutSize = size;
	};

	const auto reach = _face->getLayoutState().computeSize.x * 0.5F;
	auto dot = centre;
	if (not _mixed && hasMarks()) {
		const auto point = directionPointOf(_angles);
		dot += math::fvec2 { static_cast<f32>(point.offset.x), -static_cast<f32>(point.offset.y) } * reach;
	}

	place(_face, centre);
	place(_grid, centre);
	place(_needle, centre);
	place(_dot, dot);
	place(_letter, centre - math::fvec2 { 0.F, letterRatio * reach });
}

void uikit::DirectionDial::render(const ptr<ReflowCommandBuffer> cmd_) {

	const auto front = isFront();
	if (_face->state().isVisible()) {
		_face->render(cmd_);
	}

	if (not front) {
		drawMarks(cmd_);
	}

	if (_grid->state().isVisible()) {
		drawGrid(cmd_);
	}

	if (_letter->state().isVisible()) {
		_letter->render(cmd_);
	}

	if (front) {
		drawMarks(cmd_);
	}
}

bool uikit::DirectionDial::isFront() const noexcept {
	return _mixed || directionPointOf(_angles).front;
}

bool uikit::DirectionDial::hasMarks() const noexcept {
	return _shown && std::isfinite(_angles.x) && std::isfinite(_angles.y);
}

void uikit::DirectionDial::restyleMarks() {

	const auto front = isFront();
	wear(*_needle, front ? UikitComponentNames::directionGlobeNeedle : UikitComponentNames::directionGlobeNeedleBack);

	auto dot = front ? UikitComponentNames::directionGlobeDot : UikitComponentNames::directionGlobeDotBack;
	if (_mixed) {
		dot = UikitComponentNames::directionGlobeDotMixed;
	}

	wear(*_dot, dot);
}

void uikit::DirectionDial::drawGrid(const ptr<ReflowCommandBuffer> cmd_) const {

	const auto& style = _grid->getStyleAttributes();
	const auto color = style.valueOf<attr::PaintStyle::borderColor>();
	const auto line = style.valueOf<attr::PaintStyle::borderWidth>();

	// Both lines end at the inner side of the edge of the face
	const auto centre = middleOf(*_face);
	const auto inner = radius() - _face->getStyleAttributes().valueOf<attr::PaintStyle::borderWidth>();
	const auto outerRadii = math::fvec2 { inner, radius() * horizonRatio + line * 0.5F };
	const auto innerRadii = outerRadii - math::fvec2 { line };

	const auto on = [centre](const math::fvec2 radii_, const u32 piece_) {
		const auto angle = 2.F * std::numbers::pi_v<f32> * static_cast<f32>(piece_) / static_cast<f32>(horizonPieces);
		return centre + radii_ * math::fvec2 { std::cos(angle), std::sin(angle) };
	};

	auto outerEnd = on(outerRadii, 0u);
	auto innerEnd = on(innerRadii, 0u);
	for (auto piece = 1u; piece <= horizonPieces; ++piece) {
		const auto nextOuter = on(outerRadii, piece);
		const auto nextInner = on(innerRadii, piece);
		cmd_->drawQuad(outerEnd, nextOuter, nextInner, innerEnd, color);
		outerEnd = nextOuter;
		innerEnd = nextInner;
	}

	const auto half = math::fvec2 { line * 0.5F, inner };
	cmd_->drawRect(centre - half, centre + half, color);
}

void uikit::DirectionDial::drawMarks(const ptr<ReflowCommandBuffer> cmd_) const {

	if (not hasMarks()) {
		return;
	}

	if (not _mixed && _needle->state().isVisible()) {
		drawNeedle(cmd_);
	}

	if (_dot->state().isVisible()) {
		_dot->render(cmd_);
	}
}

void uikit::DirectionDial::drawNeedle(const ptr<ReflowCommandBuffer> cmd_) const {

	const auto& style = _needle->getStyleAttributes();
	const auto color = style.valueOf<attr::PaintStyle::borderColor>();
	const auto width = style.valueOf<attr::PaintStyle::borderWidth>();

	// The light ray: from the dot through the centre, a third as far beyond it
	const auto centre = middleOf(*_face);
	const auto from = middleOf(*_dot);
	const auto tip = centre - (from - centre) / 3.F;
	const auto along = tip - from;
	const auto length = std::hypot(along.x, along.y);

	const auto dotWidth = _dot->getLayoutState().layoutSize.x;
	const auto headLength = dotWidth * headLengthRatio;

	// Seen from the front or the back the ray has no direction, the dot says it all
	if (length <= headLength) {
		return;
	}

	const auto direction = along / length;
	const auto across = math::fvec2 { -direction.y, direction.x };
	const auto base = tip - direction * headLength;

	const auto half = across * (width * 0.5F);
	cmd_->drawQuad(from + half, base + half, base - half, from - half, color);

	const auto wing = across * (dotWidth * headWidthRatio * 0.5F);
	cmd_->drawQuad(base + wing, tip, base - wing, base - wing, color);
}

sptr<uikit::DirectionDial> uikit::makeDirectionDial() {
	auto dial = make_sptr<DirectionDial>();
	dial->build();
	return dial;
}

/**/

namespace {
	math::fvec2 middleOf(ref<const Widget> widget_) noexcept {
		const auto& state = widget_.getLayoutState();
		return state.layoutOffset + state.layoutSize * 0.5F;
	}

	void wear(ref<uikit::Surface> surface_, const StringView component_) {
		if (surface_.component != component_) {
			surface_.component = String { component_ };
			surface_.cascadeContextChange(true);
		}
	}
}
