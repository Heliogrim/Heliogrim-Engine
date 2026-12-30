#include "Section.hpp"

#include <Editor.UI/EditorUiComponentNames.hpp>

#include "FoldHeader.hpp"

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::editor::ui;
using namespace hg;

namespace {
	[[nodiscard]] sptr<Collapse> makeFold(mref<FoldHeaderOptions> options_);
}

sptr<Collapse> editor::ui::makeSection(String title_, SharedPtr<Widget> icon_) {
	auto section = makeFold({ .style = FoldStyle::eSection, .title = ::hg::move(title_), .icon = ::hg::move(icon_) });

	auto footer = make_sptr<uikit::VerticalLayout>();
	footer->set<attr::BoxLayout::widthGrow>(1.F);
	footer->set<attr::FlexLayout::rowGap>(0.F);
	footer->addChild(uikit::makeSpacer(EditorUiComponentNames::sectionFootPad));
	footer->addChild(uikit::makeSpacer(EditorUiComponentNames::sectionLine));
	section->setFooter(::hg::move(footer));

	return section;
}

sptr<Collapse> editor::ui::makeAdvancedFold(const u32 count_, String hint_) {
	auto fold = makeFold({
		.style = FoldStyle::eAdvanced,
		.title = std::format(R"(Advanced · {} more)", count_),
		.trailing = ::hg::move(hint_)
	});
	fold->collapse();
	return fold;
}

/**/

namespace {
	sptr<Collapse> makeFold(mref<FoldHeaderOptions> options_) {
		auto header = make_sptr<FoldHeader>();
		header->set<attr::BoxLayout::widthGrow>(1.F);
		header->build(::hg::move(options_));

		auto fold = make_sptr<Collapse>();
		fold->set<attr::BoxLayout::widthGrow>(1.F);
		fold->setHeader(::hg::move(header));
		return fold;
	}
}
