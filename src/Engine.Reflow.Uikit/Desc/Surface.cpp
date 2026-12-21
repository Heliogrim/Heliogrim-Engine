#include "Surface.hpp"

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

Surface::Surface() :
	InheritMeta(ReflowClassList { "[Surface]"sv }, nullptr),
	component(),
	instance() {}

Surface::~Surface() = default;

string Surface::getTag() const noexcept {
	return std::format(R"(Surface <{:#x}>)", reinterpret_cast<u64>(this));
}

void Surface::onStyleStatesChanged() {
	Paint::onStyleStatesChanged();
	const AttributeBatch batch { *this };
	restyle();
}

void Surface::cascadeContextChange(bool invalidate_) {
	{
		const AttributeBatch batch { *this };
		restyle();
	}
	// Skips Paint's override, which would resolve the legacy class themes on top.
	Widget::cascadeContextChange(invalidate_);
}

void Surface::restyle() {
	// Resolve onto fresh defaults, so a state removed since the last resolve gives its slots back to the base.
	PaintStyleAttributes next {};

	auto states = styleStates();
	if (stateHost) {
		states = states | stateHost->styleStates();

	} else if (inheritStates) {
		if (const auto host = parent()) {
			states = states | host->styleStates();
		}
	}

	if (getEffectiveProvisioner() != None && not component.empty()) {
		ReflowClassList classes {};
		classes.add(component);
		// No legacy slots: legacy class themes do not apply to a surface, only its component style and instance rule.
		theming::resolveStyle<PaintStyleAttributes>(
			getEffectiveProvisioner()->getContext(),
			classes,
			states,
			instance,
			next
		);

		// Box rules are state-free: a state must never resize a row. Only the slots the rule sets are written.
		theming::resolveStyle<BoxLayoutAttributes>(
			getEffectiveProvisioner()->getContext(),
			classes,
			StyleStates {},
			theming::StyleRule<BoxLayoutAttributes> {},
			getLayoutAttributes()
		);

	} else {
		instance.applyTo(next);
	}

	// Per-slot update marks only the slots whose value changed.
	theming::StyleRule<PaintStyleAttributes>::full(next).applyTo(getStyleAttributes());
}

sptr<uikit::Surface> uikit::makeStateSurface(const StringView component_) {
	auto surface = make_sptr<Surface>();
	surface->component = String { component_ };
	surface->inheritStates = true;
	return surface;
}

sptr<uikit::Surface> uikit::makeSpacer(const StringView component_) {
	auto spacer = make_sptr<Surface>();
	spacer->component = String { component_ };
	return spacer;
}

sptr<uikit::Surface> uikit::makeFieldSurface(ref<InputBase> host_) {
	auto surface = make_sptr<Surface>();
	surface->component = String { UikitComponentNames::field };
	surface->stateHost = &host_;
	host_.setStateFollower(surface.get());
	return surface;
}
