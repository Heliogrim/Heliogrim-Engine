#include "PropertyHead.hpp"

#include <Editor.UI/EditorUiComponentNames.hpp>
#include <Editor.UI/Widget/EditorIcon.hpp>
#include <Editor.UI/Widget/IconButton.hpp>

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	[[nodiscard]] sptr<uikit::Text> makeHeadText(const StringView name_, ref<const Source<String>> source_);
}

sptr<Widget> editor::ui::makePropertyHead(
	Source<String> name_,
	Source<String> type_,
	wptr<uikit::TooltipService> tooltips_
) {

	/* A list of at most one head, not a show: a show keeps the hidden head with the texts of its last subject. */
	auto shown = name_ | map(
		[one = Vector<u8> { 0u }, none = Vector<u8> {}](ref<const String> text_) -> ref<const Vector<u8>> {
			return text_.empty() ? none : one;
		}
	);
	auto head = uikit::makeForEach(
		listOf(::hg::move(shown), IdentityFn {}),
		[name = ::hg::move(name_), type = ::hg::move(type_), tooltips = ::hg::move(tooltips_)](
			ref<const u8>,
			ref<const sptr<Signal<u8>>>
		) -> sptr<Widget> {

			using Names = EditorUiComponentNames;

			auto row = make_sptr<uikit::HorizontalLayout>();
			row->set<attr::BoxLayout::widthGrow>(1.F);
			row->set<attr::BoxLayout::heightGrow>(1.F);
			row->set<attr::FlexLayout::colGap>(0.F);
			row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

			row->addChild(makeIcon("panel.actor", Names::propertyHeadIcon, *row));
			row->addChild(uikit::makeSpacer(Names::propertyHeadGap));

			/* Only the name gives way, so the type stays visible. */
			auto nameText = makeHeadText(Names::propertyHeadName, name);
			nameText->set<attr::BoxLayout::widthShrink>(1.F);
			nameText->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 0.F });
			row->addChild(::hg::move(nameText));
			row->addChild(uikit::makeSpacer(Names::propertyHeadGap));

			auto typeText = makeHeadText(Names::propertyHeadType, type);
			typeText->set<attr::BoxLayout::widthGrow>(1.F);
			typeText->set<attr::BoxLayout::widthShrink>(0.F);
			row->addChild(::hg::move(typeText));
			row->addChild(uikit::makeSpacer(Names::propertyHeadGap));

			auto ide = makeIconButton("kit.code", {});
			ide->setEnabled(false);
			if (const auto service = tooltips.lock(); service != nullptr) {
				service->attach(ide, uikit::TooltipContent { .text = "Opening source files is not available yet." });
			}
			row->addChild(::hg::move(ide));

			auto head = make_sptr<uikit::Stack>(ReflowClassList { Names::propertyHead });
			head->set<attr::BoxLayout::widthGrow>(1.F);
			head->addChild(::hg::move(row));

			auto column = make_sptr<uikit::VerticalLayout>();
			column->set<attr::BoxLayout::widthGrow>(1.F);
			column->set<attr::FlexLayout::rowGap>(0.F);
			column->addChild(::hg::move(head));
			column->addChild(uikit::makeSpacer(uikit::UikitComponentNames::islandDivider));
			column->addChild(uikit::makeSpacer(Names::propertyHeadPad));
			return column;
		}
	);
	head->set<attr::BoxLayout::widthGrow>(1.F);
	return head;
}

/**/

namespace {
	sptr<uikit::Text> makeHeadText(const StringView name_, ref<const Source<String>> source_) {

		auto text = make_sptr<uikit::Text>(ReflowClassList { name_ }, nullptr);

		/* Set here as well, the binding first runs at the next tick. */
		auto value = String {};
		if (source_.read(value)) {
			text->setText(value);
		}

		bindSlot<attr::TextData::text>(*text, source_);
		return text;
	}
}
