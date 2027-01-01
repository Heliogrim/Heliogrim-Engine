#include "LockBar.hpp"

#include <Editor.UI/EditorUiComponentNames.hpp>
#include <Editor.UI/Widget/EditorIcon.hpp>

#include "PropertyHead.hpp"

import Editor.UI;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	[[nodiscard]] String lockedLineOf(ref<const String> name_);
}

sptr<Widget> editor::ui::makeLockBar(Source<bool> locked_, Source<String> name_) {

	/* A list of at most one bar, so that an unlocked panel holds none. */
	auto shown = locked_ | map(
		[one = Vector<u8> { 0u }, none = Vector<u8> {}](ref<const bool> value_) -> ref<const Vector<u8>> {
			return value_ ? one : none;
		}
	);
	auto bar = uikit::makeForEach(
		listOf(::hg::move(shown), IdentityFn {}),
		[line = name_ | map(&lockedLineOf)](ref<const u8>, ref<const sptr<Signal<u8>>>) -> sptr<Widget> {

			using Names = EditorUiComponentNames;

			auto row = make_sptr<uikit::HorizontalLayout>();
			row->set<attr::BoxLayout::widthGrow>(1.F);
			row->set<attr::FlexLayout::colGap>(0.F);
			row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

			row->addChild(makeIcon("panel.lock", Names::lockBarIcon, *row));
			row->addChild(uikit::makeSpacer(Names::lockBarGap));

			auto text = makeBoundText(Names::lockBarText, line);
			text->set<attr::BoxLayout::widthGrow>(1.F);
			text->set<attr::BoxLayout::widthShrink>(1.F);
			text->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 0.F });
			row->addChild(::hg::move(text));

			auto surface = make_sptr<uikit::Stack>(ReflowClassList { Names::lockBarSurface });
			surface->set<attr::BoxLayout::widthGrow>(1.F);
			surface->addChild(::hg::move(row));

			auto margin = make_sptr<uikit::Stack>(ReflowClassList { Names::lockBar });
			margin->set<attr::BoxLayout::widthGrow>(1.F);
			margin->addChild(::hg::move(surface));
			return margin;
		}
	);
	bar->set<attr::BoxLayout::widthGrow>(1.F);
	return bar;
}

/**/

namespace {
	String lockedLineOf(ref<const String> name_) {
		auto line = String {};
		std::format_to(
			std::back_inserter(line),
			"Locked to {} \u00B7 selection in the scene no longer changes this panel",
			name_
		);
		return line;
	}
}
