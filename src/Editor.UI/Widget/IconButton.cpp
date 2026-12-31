#include "IconButton.hpp"

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>

#include "EditorIcon.hpp"
#include "../EditorUiComponentNames.hpp"

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

sptr<uikit::ActionButton> editor::ui::makeIconButton(const StringView icon_, std::function<void()> onClick_) {
	auto button = make_sptr<uikit::ActionButton>();
	button->set<attr::BoxLayout::widthShrink>(0.F);
	button->set<attr::BoxLayout::heightShrink>(0.F);
	button->onClick = ::hg::move(onClick_);
	button->addChild(uikit::makeStateSurface(uikit::UikitComponentNames::islandAction));

	auto glyph = make_sptr<uikit::HorizontalLayout>();
	glyph->set<attr::FlexLayout::justify>(ReflowSpacing::eSpaceAround);
	glyph->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	glyph->addChild(makeIcon(icon_, EditorUiComponentNames::iconButtonGlyph, *button));
	button->addChild(::hg::move(glyph));
	return button;
}
