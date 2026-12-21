#include "Image.hpp"

import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

Image::Image() :
	Image(ReflowClassList { "[Image]"sv }, nullptr) {}

Image::Image(mref<ReflowClassList> classList_, mref<SharedPtr<Widget>> parent_) :
	InheritMeta(::hg::move(classList_), ::hg::move(parent_)),
	Atom({}, {}, { .styleAttributes = ImageStyleAttributes { ReflowAlphaMode::eNone, engine::color { 255.F, 255.F, 255.F, 255.F } } }),
	_uvs(
		{
			math::vec2 { 0.F, 0.F },
			math::vec2 { 1.F, 0.F },
			math::vec2 { 1.F, 1.F },
			math::vec2 { 0.F, 1.F }
		}
	) {
	bindAttributeOwner(this);
}

Image::~Image() = default;

string Image::getTag() const noexcept {
	return std::format(R"(Image <{:#x}>)", reinterpret_cast<u64>(this));
}

void Image::render(const ptr<ReflowCommandBuffer> cmd_) {

	const auto innerOffset = _layoutState.layoutOffset;
	const auto innerSize = _layoutState.layoutSize;

	// Resource wins; the plain image attribute is for callers that keep the view alive themselves (none in src today).
	nmpt<graphics::TextureLikeObject> image = getDataAttributes().valueOf<attr::ImageData::image>();
	if (_resource != nullptr) {
		const auto* const value = _resource->peek();
		image = value != nullptr ? nmpt<graphics::TextureLikeObject> { value->get() } : nmpt<graphics::TextureLikeObject> {};
	}

	if (image == nullptr) {
		return;
	}

	cmd_->drawImage(
		math::vec2 { innerOffset.x, innerOffset.y },
		_uvs[0],
		math::vec2 { innerOffset.x + innerSize.x, innerOffset.y },
		_uvs[1],
		math::vec2 { innerOffset.x + innerSize.x, innerOffset.y + innerSize.y },
		_uvs[2],
		math::vec2 { innerOffset.x, innerOffset.y + innerSize.y },
		_uvs[3],
		image,
		{
			getStyleAttributes().valueOf<attr::ImageStyle::alpha>(),
			getStyleAttributes().valueOf<attr::ImageStyle::tint>()
		}
	);
}

void Image::onStyleStatesChanged() {
	Widget::onStyleStatesChanged();

	if (stateHost.expired()) {
		return;
	}

	const AttributeBatch batch { *this };

	if (getEffectiveProvisioner() != None) {
		resolveImageStyle();
	}
}

void Image::cascadeContextChange(bool invalidate_) {
	const AttributeBatch batch { *this };

	if (getEffectiveProvisioner() != None) {
		// TODO: Image layout is not taken from the theme yet; resolve BoxLayoutAttributes here once it is.
		resolveImageStyle();
	}

	/**/

	Widget::cascadeContextChange(invalidate_);
}

PrefetchSizing Image::prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const {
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

PassPrefetchSizing Image::passPrefetchSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) const {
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

math::fvec2 Image::getShrinkFactor() const noexcept {
	return {
		getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(),
		getLayoutAttributes().valueOf<attr::BoxLayout::heightShrink>()
	};
}

math::fvec2 Image::getGrowFactor() const noexcept {
	return {
		getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(),
		getLayoutAttributes().valueOf<attr::BoxLayout::heightGrow>()
	};
}

void Image::resolveImageStyle() {
	// A hosted image resolves onto fresh defaults, so a state removed since the last resolve gives its slots back to the base.
	ImageStyleAttributes next {};
	const auto host = stateHost.lock();
	auto& target = host ? next : getStyleAttributes();

	theming::resolveStyle<ImageStyleAttributes, attr::ImageStyle::alpha, attr::ImageStyle::tint>(
		getEffectiveProvisioner()->getContext(),
		_staticClassList,
		host ? host->styleStates() | styleStates() : StyleStates {},
		theming::StyleRule<ImageStyleAttributes> {},
		target
	);

	if (host) {
		theming::StyleRule<ImageStyleAttributes>::full(next).applyTo(getStyleAttributes());
	}
}
