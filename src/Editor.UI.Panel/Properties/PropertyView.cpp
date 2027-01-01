#include "PropertyView.hpp"

#include <Editor.UI/EditorUiComponentNames.hpp>
#include <Editor.UI/Widget/EditorIcon.hpp>

#include "ComponentChips.hpp"
#include "LockBar.hpp"
#include "PropertyHead.hpp"
#include "PropertyModel.hpp"
#include "PropertySearch.hpp"

import Editor.UI;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	[[nodiscard]] String titleOf(ref<const PropertySection> item_);

	[[nodiscard]] FoldKey foldKeyOf(ref<const PropertySection> item_);

	/* The initial states are an open section and a closed Advanced. */
	void applyFoldStates(
		ref<const FoldStates> states_,
		ref<const FoldKey> key_,
		ref<Collapse> section_,
		const ptr<Collapse> advanced_
	);

	[[nodiscard]] SharedPtr<Widget> makeSectionView(
		ref<const PropertySectionKey> key_,
		ref<const Signal<PropertySection>> section_,
		ref<const wptr<uikit::TooltipService>> tooltips_,
		ref<const sptr<SectionRegistry>> registry_
	);
}

PropertyView::PropertyView(
	ref<PropertyController> controller_,
	mref<SharedPtr<uikit::Card>> main_,
	mref<std::weak_ptr<uikit::VScrollBox>> container_,
	mref<sptr<SectionRegistry>> registry_
) :
	_controller(controller_),
	main(::hg::move(main_)),
	container(::hg::move(container_)),
	sections(::hg::move(registry_)) {}

UniquePtr<PropertyView> editor::ui::makePropertyView(
	ref<PropertyController> controller_,
	PropertyViewOptions options_
) {

	const auto container = make_sptr<uikit::VScrollBox>();
	container->set<attr::FlexLayout::rowGap>(0.F);
	container->set<attr::BoxLayout::widthGrow>(1.F);
	container->set<attr::BoxLayout::heightGrow>(1.F);
	/* The box scrolls this one child; not shrinking keeps it as high as the sections. */
	auto body = make_sptr<uikit::FilterColumn>();
	body->set<attr::FlexLayout::rowGap>(0.F);
	body->set<attr::BoxLayout::widthGrow>(1.F);
	body->set<attr::BoxLayout::heightShrink>(0.F);
	auto list = make_sptr<uikit::FilterColumn>();
	list->set<attr::FlexLayout::rowGap>(0.F);
	list->set<attr::BoxLayout::widthGrow>(1.F);
	auto noMatch = make_sptr<uikit::Text>(ReflowClassList { EditorUiComponentNames::propertySearchEmpty }, nullptr);
	noMatch->setText("No property matches.");
	body->addChild(clone(list));
	body->addChild(clone(noMatch));
	body->setShown(noMatch, false);
	container->addChild(clone(body));

	auto registry = make_sptr<SectionRegistry>();
	uikit::bindChildren(
		*list,
		::hg::move(options_.sections),
		/* Shared with the sections, which may outlive the controller. */
		[tooltips = options_.tooltips, registry](
		ref<const PropertySectionKey> key_,
		ref<const sptr<Signal<PropertySection>>> section_
	) {
			return makeSectionView(key_, *section_, tooltips, registry);
		}
	);

	// The island already draws the frame, so the card is a bare host without the themed background.
	auto card = make_sptr<uikit::Card>();
	/* A card stacks its children, so the column puts the head above the scroll box. */
	auto column = make_sptr<uikit::VerticalLayout>();
	column->set<attr::BoxLayout::widthGrow>(1.F);
	column->set<attr::BoxLayout::heightGrow>(1.F);
	column->set<attr::FlexLayout::rowGap>(0.F);
	/* Weak, the panel holds the button which holds this. */
	auto actions = HeadActions {
		.toggleLock = [toggle = ::hg::move(options_.toggleLock), weak = std::weak_ptr { card }]() {
			if (const auto panel = weak.lock(); panel != nullptr) {
				toggle(panel);
			}
		},
		.openMore = ::hg::move(options_.openMore)
	};
	auto chips = ComponentChipsOptions {
		.components = ::hg::move(options_.components),
		.shown = options_.shown,
		.actorName = options_.name,
		.actorKey = options_.shown | map(&service::actorKeyOf),
		.onShow = [show = ::hg::move(options_.show), weak = std::weak_ptr { card }](ref<const engine::acs::ComponentKey> key_) {
			if (const auto panel = weak.lock(); panel != nullptr) {
				show(key_, panel);
			}
		},
		.openTree = ::hg::move(options_.openTree),
		.tooltips = options_.tooltips
	};
	column->addChild(
		makePropertyHead(
			options_.name,
			::hg::move(options_.type),
			options_.locked,
			::hg::move(actions),
			::hg::move(options_.tooltips)
		)
	);
	column->addChild(makeLockBar(::hg::move(options_.locked), ::hg::move(options_.name)));
	column->addChild(makeComponentChips(::hg::move(chips)));
	auto search = make_sptr<uikit::Stack>(ReflowClassList { EditorUiComponentNames::propertySearch });
	const auto field = uikit::makeSearchField(
		"Filter properties and values",
		makeIcon("header.search"sv, uikit::UikitComponentNames::searchIcon, *column)
	);
	attachSearch(make_sptr<PropertySearch>(registry), *container, body, field, noMatch);
	search->addChild(clone(field));
	column->addChild(::hg::move(search));
	column->addChild(clone(container));
	card->addChild(::hg::move(column));

	return make_uptr<PropertyView>(controller_, ::hg::move(card), container, ::hg::move(registry));
}

/**/

namespace {
	[[nodiscard]] String titleOf(ref<const PropertySection> item_) {
		auto title = String { item_.property->section };
		if (const auto suffix = titleSuffixOf(item_); not suffix.empty()) {
			std::format_to(std::back_inserter(title), " \u00B7 {}", suffix);
		}
		if (item_.sameTitleBefore > 0u) {
			std::format_to(std::back_inserter(title), " {}", item_.sameTitleBefore + 1u);
		}

		return title;
	}

	[[nodiscard]] FoldKey foldKeyOf(ref<const PropertySection> item_) {
		return FoldKey { .property = item_.property, .type = item_.componentType, .occurrence = item_.sameTypeBefore };
	}

	void applyFoldStates(
		ref<const FoldStates> states_,
		ref<const FoldKey> key_,
		ref<Collapse> section_,
		const ptr<Collapse> advanced_
	) {

		section_.setCollapsed(states_.isCollapsed(key_, false));
		if (advanced_ != nullptr) {
			advanced_->setCollapsed(states_.isCollapsed(advancedKeyOf(key_), true));
		}
	}

	[[nodiscard]] SharedPtr<Widget> makeSectionView(
		ref<const PropertySectionKey> key_,
		ref<const Signal<PropertySection>> section_,
		ref<const wptr<uikit::TooltipService>> tooltips_,
		ref<const sptr<SectionRegistry>> registry_
	) {
		const auto property = key_.first;

		/* Set here as well, the binding first runs at the next tick. */
		auto section = makeSection(titleOf(section_.value()));
		const auto header = Cast<FoldHeader>(section->children()->getChild<0>());
		if (header == nullptr) { ::hg::panic("makeSectionView: section has no fold header."); }

		bindSlot<attr::TextData::text>(*header->titleText(), section_.source() | map(&titleOf));

		/**/

		auto content = make_sptr<uikit::FilterColumn>();
		content->set<attr::FlexLayout::rowGap>(0.F);
		content->set<attr::BoxLayout::widthGrow>(1.F);
		const auto target = make_sptr<service::PropertyTarget>(
			section_.source() | map([](ref<const PropertySection> item_) { return item_.target; })
		);
		const auto context = service::PropertyContext { target, tooltips_ };
		content->addChild(property->view(context));

		/* The key whose state the folds show, a toggle is stored under it. */
		const auto shown = make_sptr<FoldKey>(foldKeyOf(section_.value()));
		auto advanced = Opt<sptr<Collapse>> {};
		auto advancedContent = sptr<uikit::FilterColumn> {};
		if (property->advanced != None) {
			const auto& fold = advanced.emplace(
				makeAdvancedFold(property->advanced->count, property->advanced->hint)
			);
			advancedContent = Cast<uikit::FilterColumn>(property->advanced->view(context));
			if (advancedContent == nullptr) { ::hg::panic("makeSectionView: Advanced view is no filter column."); }
			fold->setContent(advancedContent);
			fold->onToggle = [registry = registry_, shown](const bool collapsed_) {
				registry->folds().set(advancedKeyOf(*shown), collapsed_);
			};
			content->addChild(clone(fold));
		}

		section->setContent(content);
		section->onToggle = [registry = registry_, shown](const bool collapsed_) {
			registry->folds().set(*shown, collapsed_);
		};

		const auto inner = advanced.has_value() ? advanced->get() : nullptr;
		applyFoldStates(registry_->folds(), *shown, *section, inner);
		/* The binding belongs to the section, which owns the Advanced fold. */
		watch(
			*section,
			"foldKey",
			section_.source() | map(&foldKeyOf),
			[registry = registry_, shown, outer = section.get(), inner](ref<const FoldKey> next_) {
				if (next_ != *shown) {
					*shown = next_;
					applyFoldStates(registry->folds(), *shown, *outer, inner);
				}
			}
		);
		/* What was typed for the old component must not stay with the new one. */
		watch(
			*section,
			"target",
			section_.source() | map([](ref<const PropertySection> item_) { return item_.target; }),
			[target = section_.value().target, outer = section.get()](
				ref<const engine::acs::ComponentKey> next_
			) mutable {
				const auto moved = not service::sameSubject(target, next_);
				target = next_;
				if (moved) {
					settleEdits(outer->children()->getChild<1uL>());
				}
			}
		);

		registry_->add(
			LiveSection {
				.section = section,
				.advanced = advanced.value_or(nullptr),
				.content = content,
				.advancedContent = advancedContent,
				.key = shown,
				.target = target
			}
		);
		return section;
	}
}
