#include "MenuSpacer.hpp"

#include <Editor.UI/EditorUiComponentNames.hpp>

import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

MenuSpacer::MenuSpacer() :
	InheritMeta(ReflowClassList { EditorUiComponentNames::menuSpacer }) {}

MenuSpacer::~MenuSpacer() = default;

String MenuSpacer::getTag() const noexcept {
	return std::format(R"(MenuSpacer <{:#x}>)", reinterpret_cast<u64>(this));
}

/**/

SharedPtr<MenuSpacer> editor::ui::makeMenuSpacer() {

	auto spacer = make_sptr<MenuSpacer>();
	spacer->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);

	/**/

	auto render = uikit::makeSpacer("[MenuSpacer] > line"sv);
	render->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);

	/**/

	spacer->addChild(::hg::move(render));
	return spacer;
}
