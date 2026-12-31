#include "PropertyHead.hpp"

#include <Editor.UI/EditorUiComponentNames.hpp>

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

sptr<Widget> editor::ui::makePropertyHead(Source<String> name_, Source<String> type_) {

	/* A list of at most one head, not a show: a show keeps the hidden head with the texts of its last subject. */
	auto shown = name_ | map(
		[one = Vector<u8> { 0u }, none = Vector<u8> {}](ref<const String> text_) -> ref<const Vector<u8>> {
			return text_.empty() ? none : one;
		}
	);
	return uikit::makeForEach(
		listOf(::hg::move(shown), IdentityFn {}),
		[name = ::hg::move(name_), type = ::hg::move(type_)](
			ref<const u8>,
			ref<const sptr<Signal<u8>>>
		) -> sptr<Widget> {

			using Names = EditorUiComponentNames;

			auto row = make_sptr<uikit::HorizontalLayout>();
			row->set<attr::BoxLayout::widthGrow>(1.F);
			row->set<attr::FlexLayout::colGap>(0.F);
			row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

			/* Only the name gives way, so the type stays visible. */
			auto nameText = makeHeadText(Names::propertyHeadName, name);
			nameText->set<attr::BoxLayout::widthShrink>(1.F);
			nameText->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 0.F });
			row->addChild(::hg::move(nameText));
			row->addChild(uikit::makeSpacer(Names::propertyHeadGap));

			auto typeText = makeHeadText(Names::propertyHeadType, type);
			typeText->set<attr::BoxLayout::widthShrink>(0.F);
			row->addChild(::hg::move(typeText));

			auto head = make_sptr<uikit::Stack>(ReflowClassList { Names::propertyHead });
			head->addChild(::hg::move(row));
			return head;
		}
	);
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
