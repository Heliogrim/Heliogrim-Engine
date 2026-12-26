#include "PropertyView.hpp"

import Editor.UI;
import Editor.UI.Service;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	[[nodiscard]] String titleOf(ref<const PropertySection> item_);

	[[nodiscard]] SharedPtr<Widget> makeSection(
		ref<const PropertySectionKey> key_,
		ref<const Signal<PropertySection>> section_
	);
}

PropertyView::PropertyView(
	ref<PropertyController> controller_,
	mref<SharedPtr<uikit::Card>> main_,
	mref<std::weak_ptr<uikit::VScrollBox>> container_
) :
	_controller(controller_),
	main(::hg::move(main_)),
	container(::hg::move(container_)) {}

UniquePtr<PropertyView> editor::ui::makePropertyView(
	ref<PropertyController> controller_,
	sptr<PropertySectionList> sections_
) {

	const auto container = make_sptr<uikit::VScrollBox>();
	container->set<attr::BoxLayout::widthGrow>(1.F);
	container->set<attr::BoxLayout::heightGrow>(1.F);
	container->set<attr::BoxLayout::padding>(Padding { 8.F });
	uikit::bindChildren(
		*container,
		::hg::move(sections_),
		[](ref<const PropertySectionKey> key_, ref<const sptr<Signal<PropertySection>>> section_) {
			return makeSection(key_, *section_);
		}
	);

	// The island already draws the frame, so the card is a bare host without the themed background.
	auto card = make_sptr<uikit::Card>();
	card->addChild(clone(container));

	return make_uptr<PropertyView>(controller_, ::hg::move(card), container);
}

/**/

namespace {
	[[nodiscard]] String titleOf(ref<const PropertySection> item_) {
		if (item_.sameTitleBefore == 0u) {
			return item_.property->section;
		}

		return std::format("{} {}", item_.property->section, item_.sameTitleBefore + 1u);
	}

	[[nodiscard]] SharedPtr<Widget> makeSection(
		ref<const PropertySectionKey> key_,
		ref<const Signal<PropertySection>> section_
	) {
		const auto property = key_.first;

		auto section = make_sptr<Collapse>();
		section->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);

		auto sectionTitle = make_sptr<uikit::Stack>();
		sectionTitle->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
		sectionTitle->addChild(make_sptr<uikit::Paint>(ReflowClassList { "[PropertySectionHeader]"sv }, nullptr));

		auto title = make_sptr<uikit::Text>();
		/* Set here as well, the binding first runs at the next tick. */
		title->setText(titleOf(section_.value()));
		bindSlot<attr::TextData::text>(*title, section_.source() | map(&titleOf));
		sectionTitle->addChild(::hg::move(title));

		/**/

		auto content = make_sptr<uikit::VerticalLayout>();
		content->set<attr::BoxLayout::widthGrow>(1.F);
		content->set<attr::BoxLayout::padding>(Padding { 4.F });
		content->addChild(
			property->view(
				make_sptr<service::PropertyTarget>(
					section_.source() | map([](ref<const PropertySection> item_) { return item_.target; })
				)
			)
		);

		section->setHeader(::hg::move(sectionTitle));
		section->setContent(::hg::move(content));
		return section;
	}
}
