#include "EdgeStripBar.hpp"

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Atom/Text.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>

import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	[[nodiscard]] ReflowUnit absolute(const float value_);
}

EdgeStripBar::EdgeStripBar(const EdgeStrip edge_) :
	Stack(),
	_edge(edge_) {

	if (_edge == EdgeStrip::eBottom) {
		_row = make_sptr<HorizontalLayout>();
		set<attr::BoxLayout::minHeight>(absolute(thickness));
		set<attr::BoxLayout::maxHeight>(absolute(thickness));

	} else {
		_row = make_sptr<VerticalLayout>();
		set<attr::BoxLayout::minWidth>(absolute(thickness * 4.F));
		set<attr::BoxLayout::maxWidth>(absolute(thickness * 4.F));
	}
}

EdgeStripBar::~EdgeStripBar() = default;

string EdgeStripBar::getTag() const noexcept {
	return std::format(R"(EdgeStripBar <{:#x}>)", reinterpret_cast<u64>(this));
}

EdgeStrip EdgeStripBar::edge() const noexcept {
	return _edge;
}

void EdgeStripBar::addPanel(ref<const PanelId> panel_, const StringView title_, std::function<void()> onClick_) {
	// Lazy: children can only be attached once shared_from_this is valid.
	if (children()->empty()) {
		// The strip takes its look from the "edge-strip" component style; without one it still lays out.
		auto background = make_sptr<Surface>();
		background->component = UikitComponentNames::edgeStrip;
		addChild(::hg::move(background));
		addChild(_row);
	}

	auto button = make_sptr<ActionButton>();
	button->set<attr::BoxLayout::minHeight>(absolute(thickness));
	button->set<attr::BoxLayout::minWidth>(absolute(thickness * 3.F));

	auto text = make_sptr<Text>();
	text->setText(string { title_ });
	button->addChild(text);
	button->onClick = ::hg::move(onClick_);

	if (const auto vertical = std::dynamic_pointer_cast<VerticalLayout>(_row)) {
		vertical->addChild(button);

	} else {
		std::static_pointer_cast<HorizontalLayout>(_row)->addChild(button);
	}

	_buttons.emplace_back(panel_, ::hg::move(button));
}

sptr<Widget> EdgeStripBar::buttonOf(ref<const PanelId> panel_) const {
	const auto it = std::ranges::find_if(_buttons, [&](const auto& entry_) { return entry_.first == panel_; });
	return it != _buttons.end() ? it->second : nullptr;
}

/**/

namespace {
	ReflowUnit absolute(const float value_) {
		return ReflowUnit { .type = ReflowUnitType::eAbsolute, .value = value_ };
	}
}
