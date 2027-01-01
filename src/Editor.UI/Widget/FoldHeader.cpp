#include "FoldHeader.hpp"

#include <Editor.UI/EditorUiComponentNames.hpp>

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::editor::ui;
using namespace hg;

FoldHeader::FoldHeader() = default;

FoldHeader::~FoldHeader() = default;

string FoldHeader::getTag() const noexcept {
	return std::format(R"(FoldHeader <{:#x}>)", reinterpret_cast<u64>(this));
}

void FoldHeader::build(mref<FoldHeaderOptions> options_) {

	using Names = EditorUiComponentNames;
	const bool section = options_.style == FoldStyle::eSection;

	_staticClassList = ReflowClassList { section ? Names::sectionHead : Names::advancedHead };
	addChild(uikit::makeStateSurface(Names::foldSurface));

	auto content = make_sptr<uikit::Stack>(
		ReflowClassList { section ? Names::sectionContent : Names::advancedContent }
	);
	content->set<attr::BoxLayout::widthGrow>(1.F);

	auto row = make_sptr<uikit::HorizontalLayout>();
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::FlexLayout::colGap>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

	const auto makeText = [this](const StringView name_, ref<const string> text_) {
		auto text = make_sptr<uikit::Text>(ReflowClassList { name_ }, nullptr);
		text->stateHost = shared_from_this();
		text->setText(text_);
		return text;
	};

	_chevron = makeText(section ? Names::sectionChevron : Names::advancedChevron, "\u25BE");
	auto slot = make_sptr<uikit::Stack>(ReflowClassList { Names::foldChevronSlot });
	slot->addChild(clone(_chevron));
	row->addChild(::hg::move(slot));
	row->addChild(uikit::makeSpacer(Names::foldGap));

	if (options_.icon != nullptr) {
		row->addChild(::hg::move(options_.icon));
		row->addChild(uikit::makeSpacer(Names::foldGap));
	}

	_title = makeText(section ? Names::sectionTitle : Names::advancedTitle, string { options_.title });
	_title->set<attr::BoxLayout::widthShrink>(0.F);
	row->addChild(clone(_title));
	row->addChild(uikit::makeSpacer(Names::foldGap));

	// Takes the rest of the row, so only this text is cut
	_trailing = makeText(section ? Names::sectionTrailing : Names::advancedHint, string { options_.trailing });
	_trailing->set<attr::BoxLayout::widthGrow>(1.F);
	_trailing->set<attr::BoxLayout::widthShrink>(1.F);
	_trailing->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 0.F });
	row->addChild(clone(_trailing));

	content->addChild(::hg::move(row));
	addChild(::hg::move(content));
}

void FoldHeader::setCollapsed(const bool collapsed_) {
	using Names = EditorUiComponentNames;
	const bool section = _staticClassList.contains(Names::sectionHead)
		|| _staticClassList.contains(Names::sectionHeadClosed);
	const auto head = section ?
		(collapsed_ ? Names::sectionHeadClosed : Names::sectionHead) :
		(collapsed_ ? Names::advancedHeadClosed : Names::advancedHead);
	if (_chevron == nullptr || _staticClassList.contains(head)) {
		return;
	}

	_chevron->parent()->getStaticClassList() = ReflowClassList {
		collapsed_ ? Names::foldChevronSlotClosed : Names::foldChevronSlot
	};
	_chevron->setText(collapsed_ ? "\u203A" : "\u25BE");

	_staticClassList = ReflowClassList { head };
	// Restyles the chevron's slot with the header
	cascadeContextChange(true);
}

sptr<uikit::Text> FoldHeader::titleText() const noexcept {
	return _title;
}

void FoldHeader::setTrailing(const StringView text_) {
	if (_trailing != nullptr) {
		_trailing->setText(string { text_ });
	}
}
