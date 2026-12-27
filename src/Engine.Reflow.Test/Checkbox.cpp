#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Molecule/Input/Checkbox.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/Toggle.hpp>

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace ReflowModule {
	namespace {
		template <class Widget_>
		void mountWidget(ref<RouterFixture> fixture_, ref<const sptr<Widget_>> widget_) {
			fixture_.a->clearChildren();
			fixture_.a->addChild(widget_);
			fixture_.tick(fixture_.window);
			fixture_.router.focus(fixture_.window, widget_);
		}
	}

	TEST_F(RouterFixture, SpaceAndClickToggle) {
		const auto box = makeCheckbox(CheckboxStyle::eLamp, "Label");
		mountWidget(*this, box);
		auto changes = Vector<CheckState> {};
		box->onChange = [&changes](const CheckState state_) { changes.emplace_back(state_); };

		EXPECT_TRUE(key(::hg::engine::input::key::space).isConsumed());
		EXPECT_EQ(box->state(), CheckState::eOn);
		EXPECT_TRUE(key(::hg::engine::input::key::space).isConsumed());
		EXPECT_EQ(box->state(), CheckState::eOff);

		const auto& parts = *box->children();
		ASSERT_EQ(parts.size(), 3uz);
		for (const auto index : { 0uz, 2uz }) {
			const auto& offset = parts[index]->getLayoutState().layoutOffset;
			mouse(static_cast<s32>(offset.x + 1.F), static_cast<s32>(offset.y + 1.F), true, ::hg::engine::input::mouse::left);
			mouse(static_cast<s32>(offset.x + 1.F), static_cast<s32>(offset.y + 1.F), false, ::hg::engine::input::mouse::left);
		}

		EXPECT_EQ(changes, (Vector<CheckState> { CheckState::eOn, CheckState::eOff, CheckState::eOn, CheckState::eOff }));
	}

	TEST_F(RouterFixture, MixedGoesToOn) {
		const auto box = makeCheckbox(CheckboxStyle::eTick, {}, CheckState::eMixed);
		mountWidget(*this, box);

		EXPECT_TRUE(key(::hg::engine::input::key::space).isConsumed());
		EXPECT_EQ(box->state(), CheckState::eOn);
	}

	TEST_F(RouterFixture, DisabledIgnoresClickAndSpace) {
		const auto box = makeCheckbox(CheckboxStyle::eLamp, "Label");
		box->setEnabled(false);
		mountWidget(*this, box);
		auto changes = 0u;
		box->onChange = [&changes](CheckState) { ++changes; };

		EXPECT_FALSE(key(::hg::engine::input::key::space).isConsumed());
		const auto& offset = box->getLayoutState().layoutOffset;
		mouse(static_cast<s32>(offset.x + 1.F), static_cast<s32>(offset.y + 1.F), true, ::hg::engine::input::mouse::left);
		mouse(static_cast<s32>(offset.x + 1.F), static_cast<s32>(offset.y + 1.F), false, ::hg::engine::input::mouse::left);

		EXPECT_EQ(box->state(), CheckState::eOff);
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(RouterFixture, ToggleSpaceToggles) {
		const auto toggle = makeToggle();
		size(toggle, 30.F);
		mountWidget(*this, toggle);
		auto changes = Vector<bool> {};
		toggle->onChange = [&changes](const bool on_) { changes.emplace_back(on_); };

		EXPECT_TRUE(key(::hg::engine::input::key::space).isConsumed());
		EXPECT_TRUE(toggle->isOn());
		EXPECT_TRUE(key(::hg::engine::input::key::space).isConsumed());
		EXPECT_FALSE(toggle->isOn());
		EXPECT_EQ(changes, (Vector<bool> { true, false }));
	}

	TEST_F(RouterFixture, ToggleClickToggles) {
		const auto toggle = makeToggle();
		size(toggle, 30.F);
		mountWidget(*this, toggle);
		auto changes = Vector<bool> {};
		toggle->onChange = [&changes](const bool on_) { changes.emplace_back(on_); };

		const auto& offset = (*toggle->children())[1]->getLayoutState().layoutOffset;
		mouse(static_cast<s32>(offset.x + 1.F), static_cast<s32>(offset.y + 1.F), true, ::hg::engine::input::mouse::left);
		mouse(static_cast<s32>(offset.x + 1.F), static_cast<s32>(offset.y + 1.F), false, ::hg::engine::input::mouse::left);
		EXPECT_TRUE(toggle->isOn());

		mouse(static_cast<s32>(offset.x + 1.F), static_cast<s32>(offset.y + 1.F), true, ::hg::engine::input::mouse::left);
		mouse(static_cast<s32>(offset.x + 1.F), static_cast<s32>(offset.y + 1.F), false, ::hg::engine::input::mouse::left);
		EXPECT_FALSE(toggle->isOn());
		EXPECT_EQ(changes, (Vector<bool> { true, false }));
	}

	TEST_F(RouterFixture, ToggleDisabledIgnoresClickAndSpace) {
		const auto toggle = makeToggle();
		size(toggle, 30.F);
		toggle->setEnabled(false);
		mountWidget(*this, toggle);
		auto changes = 0u;
		toggle->onChange = [&changes](bool) { ++changes; };

		EXPECT_FALSE(key(::hg::engine::input::key::space).isConsumed());
		const auto& offset = toggle->getLayoutState().layoutOffset;
		mouse(static_cast<s32>(offset.x + 1.F), static_cast<s32>(offset.y + 1.F), true, ::hg::engine::input::mouse::left);
		mouse(static_cast<s32>(offset.x + 1.F), static_cast<s32>(offset.y + 1.F), false, ::hg::engine::input::mouse::left);

		EXPECT_FALSE(toggle->isOn());
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(RouterFixture, ToggleMixedGoesToOn) {
		const auto toggle = makeToggle(true);
		size(toggle, 30.F);
		toggle->setMixed(true);
		mountWidget(*this, toggle);

		EXPECT_TRUE(key(::hg::engine::input::key::space).isConsumed());

		EXPECT_TRUE(toggle->isOn());
		EXPECT_TRUE(toggle->styleStates().unwrap & static_cast<u8>(InteractiveStateFlagBits::eSelected));
	}

	TEST_F(RouterFixture, ToggleBlankAndMixedChangeTheKnob) {
		const auto toggle = makeToggle(true);
		const auto row = Cast<uikit::HorizontalLayout>((*toggle->children())[1]);
		ASSERT_NE(row, nullptr);
		const auto knob = Cast<Surface>((*row->children())[1]);
		ASSERT_NE(knob, nullptr);

		toggle->setMixed(true);
		EXPECT_EQ(knob->component, String { UikitComponentNames::checkboxMixed });

		toggle->setBlank(true);
		EXPECT_EQ(knob->component, String { UikitComponentNames::checkboxGlyphOff });

		toggle->setBlank(false);
		toggle->setMixed(false);
		EXPECT_EQ(knob->component, String { UikitComponentNames::toggleKnob });
	}

	TEST_F(RouterFixture, GlyphFollowsState) {
		const auto glyphOf = [](ref<const sptr<Checkbox>> box_) {
			const auto host = Cast<uikit::Stack>((*box_->children())[0]);
			return host != nullptr ? Cast<Surface>((*host->children())[1]) : nullptr;
		};

		for (const auto style : { CheckboxStyle::eLamp, CheckboxStyle::eTick }) {
			const auto box = makeCheckbox(style);
			const auto glyph = glyphOf(box);
			ASSERT_NE(glyph, nullptr);
			EXPECT_EQ(glyph->component, String { UikitComponentNames::checkboxGlyphOff });

			box->setState(CheckState::eOn);
			EXPECT_EQ(
				glyph->component,
				String { style == CheckboxStyle::eLamp ? UikitComponentNames::checkboxLampOn : UikitComponentNames::checkboxTickOn }
			);

			box->setState(CheckState::eMixed);
			EXPECT_EQ(glyph->component, String { UikitComponentNames::checkboxMixed });
		}
	}
}
