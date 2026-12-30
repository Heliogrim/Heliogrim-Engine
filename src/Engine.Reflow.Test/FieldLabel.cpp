#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>
#include <Engine.Reflow.Uikit/Exp/ActionButton.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/FieldLabel.hpp>

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg;
using namespace hg::engine::reflow;
using namespace ReflowModule;

namespace hg::test {
	/**
	 * Hover host 100x100 with a field label above a number input; default 1, value 1.
	 */
	class FieldLabel :
		public RouterFixture {
	public:
		sptr<uikit::VerticalLayout> host;
		sptr<uikit::InputFloat> input;
		sptr<uikit::FieldLabel> label;
		Vector<InputChangePhase> phases;
		Vector<f64> values;

	public:
		void SetUp() override {
			RouterFixture::SetUp();

			host = make_sptr<uikit::VerticalLayout>();
			input = uikit::makeInputFloat();
			input->setDefaultValue(SomeVal<f64>(1.));
			input->setValue(1.);
			label = uikit::makeFieldLabel("Label", Vector<SharedPtr<InputBase>> { input }, host);

			// Without a theme and a font nothing has an extent of its own
			size(host, 100.F);
			size(label->resetButton(), 10.F);
			host->addChild(label);
			host->addChild(input);

			const auto root = make_sptr<uikit::VerticalLayout>();
			root->addChild(host);
			mount(root);
			tick(window);

			::hg::discard = input->onInputChange([this](ref<const InputChangeEvent> event_) {
				phases.push_back(event_.phase);
				values.push_back(input->value());
				return EventResponse::eConsumed;
			});
		}

		void change() {
			input->setValue(2.);
			tick(window);
		}

		[[nodiscard]] math::fvec2 resetCenter() const {
			const auto& layout = label->resetButton()->getLayoutState();
			return layout.layoutOffset + layout.layoutSize / 2.F;
		}

		void hover() {
			const auto center = resetCenter();
			move(center.x, center.y);
			tick(window);
		}

		void leave() {
			move(250.F, 200.F);
			tick(window);
		}

		void click() {
			const auto center = resetCenter();
			mouse(static_cast<s32>(center.x), static_cast<s32>(center.y), true, ::hg::engine::input::mouse::left);
			mouse(static_cast<s32>(center.x), static_cast<s32>(center.y), false, ::hg::engine::input::mouse::left);
		}

		[[nodiscard]] Vector<String> dot() const {
			Vector<String> result {};
			for (const auto& child : *label->children()->front()->children()) {
				result.emplace_back(Cast<uikit::Surface>(child)->component);
			}
			return result;
		}

		[[nodiscard]] static Vector<String> shownDot() {
			return {
				String { uikit::UikitComponentNames::fieldChangedDot },
				String { uikit::UikitComponentNames::fieldLabelGap }
			};
		}

		[[nodiscard]] bool selected() const {
			return label->labelText()->styleStates() & InteractiveStateFlagBits::eSelected;
		}

		[[nodiscard]] bool resettable() const {
			return label->resetButton()->isEnabled();
		}
	};

	TEST_F(FieldLabel, DotFollowsChanged) {
		EXPECT_EQ(dot(), Vector<String> {});
		EXPECT_FALSE(selected());

		change();
		EXPECT_EQ(dot(), shownDot());
		EXPECT_TRUE(selected());

		input->setValue(1.);
		tick(window);
		EXPECT_EQ(dot(), Vector<String> {});
		EXPECT_FALSE(selected());
	}

	TEST_F(FieldLabel, DotShowsWhileMixed) {
		input->setMixed(true);
		tick(window);
		EXPECT_EQ(dot(), shownDot());
		EXPECT_TRUE(selected());

		input->setMixed(false);
		tick(window);
		EXPECT_EQ(dot(), Vector<String> {});
		EXPECT_FALSE(selected());
	}

	TEST_F(FieldLabel, ResetShowsOnlyOnHoverWhileChanged) {
		const auto button = label->resetButton();

		hover();
		EXPECT_FALSE(resettable());
		EXPECT_FALSE(button->isFocusable());

		leave();
		change();
		EXPECT_FALSE(resettable());

		hover();
		EXPECT_TRUE(resettable());
		EXPECT_TRUE(button->isFocusable());

		// Anywhere on the host counts, not only the button
		move(5.F, 25.F);
		tick(window);
		EXPECT_TRUE(resettable());

		leave();
		EXPECT_FALSE(resettable());

		const auto& row = label->getLayoutState();
		const auto& reset = button->getLayoutState();
		EXPECT_EQ(reset.layoutOffset.x + reset.layoutSize.x, row.layoutOffset.x + row.layoutSize.x);
	}

	TEST_F(FieldLabel, ReadOnlyHidesReset) {
		change();
		hover();
		ASSERT_TRUE(resettable());

		input->setReadOnly(true);
		tick(window);

		EXPECT_FALSE(resettable());
		EXPECT_EQ(dot(), shownDot());
	}

	TEST_F(FieldLabel, ClickWithoutInputsIsUnhandled) {
		const auto bare = uikit::makeFieldLabel("Bare", Vector<SharedPtr<InputBase>> {}, host);
		size(bare->labelText(), 10.F);
		mount(bare);
		tick(window);
		const auto& layout = bare->labelText()->getLayoutState();
		const auto center = layout.layoutOffset + layout.layoutSize / 2.F;

		mouse(static_cast<s32>(center.x), static_cast<s32>(center.y), true, ::hg::engine::input::mouse::left);
		const auto released = mouse(
			static_cast<s32>(center.x),
			static_cast<s32>(center.y),
			false,
			::hg::engine::input::mouse::left
		);

		EXPECT_FALSE(released.isConsumed());
	}

	TEST_F(FieldLabel, ResetClickCommitsDefaultOnce) {
		change();
		phases.clear();
		hover();

		click();
		tick(window);

		EXPECT_EQ(input->value(), 1.);
		EXPECT_EQ(phases, (Vector<InputChangePhase> { InputChangePhase::eCommit }));
		EXPECT_EQ(dot(), Vector<String> {});
		EXPECT_FALSE(resettable());
	}

	TEST_F(FieldLabel, ResetHiddenOnDisabledInput) {
		change();
		hover();
		ASSERT_TRUE(resettable());
		const auto before = label->resetButton()->getLayoutState().layoutSize;

		input->disable();
		tick(window);
		phases.clear();

		EXPECT_FALSE(resettable());
		EXPECT_FALSE(label->resetButton()->isFocusable());
		EXPECT_EQ(dot(), shownDot());
		EXPECT_EQ(label->resetButton()->getLayoutState().layoutSize.x, before.x);

		click();
		tick(window);
		EXPECT_EQ(input->value(), 2.);
		EXPECT_EQ(phases, Vector<InputChangePhase> {});
	}

	TEST_F(FieldLabel, ResetClickOnJustDisabledInputIsInert) {
		change();
		hover();
		ASSERT_TRUE(resettable());

		// No tick in between, so the button has not followed yet
		input->disable();
		phases.clear();
		click();
		tick(window);

		EXPECT_EQ(input->value(), 2.);
		EXPECT_EQ(phases, Vector<InputChangePhase> {});
	}

	TEST_F(FieldLabel, ResetClickCommitsTypedTextFirst) {
		change();
		router.focus(window, input);
		text("5");
		hover();
		ASSERT_TRUE(resettable());

		phases.clear();
		values.clear();

		click();
		tick(window);

		EXPECT_EQ(phases, (Vector<InputChangePhase> { InputChangePhase::eCommit, InputChangePhase::eCommit }));
		EXPECT_EQ(values, (Vector<f64> { 5., 1. }));
	}

	TEST_F(FieldLabel, ResetHiddenOnDestroyedHoverHost) {
		auto other = make_sptr<uikit::VerticalLayout>();
		const auto second = uikit::makeFieldLabel("Other", Vector<SharedPtr<InputBase>> { input }, other);
		size(second->resetButton(), 10.F);
		host->addChild(second);
		change();

		other->setStyleState(InteractiveStateFlagBits::eHover, true);
		tick(window);
		ASSERT_TRUE(second->resetButton()->isEnabled());

		const auto weak = wptr<uikit::VerticalLayout> { other };
		other.reset();
		ASSERT_TRUE(weak.expired());
		tick(window);

		EXPECT_FALSE(second->resetButton()->isEnabled());
		EXPECT_FALSE(second->shouldTick());
	}

	TEST_F(FieldLabel, SurvivesDestroyedInput) {
		change();
		hover();
		ASSERT_TRUE(resettable());

		const auto weak = wptr<uikit::InputFloat> { input };
		router.blur(window);
		host->removeChild(input);
		input.reset();
		ASSERT_TRUE(weak.expired());

		// Before the label could follow, then after
		click();
		tick(window);
		click();
		tick(window);

		EXPECT_EQ(dot(), Vector<String> {});
		EXPECT_FALSE(selected());
		EXPECT_FALSE(resettable());
		EXPECT_FALSE(label->shouldTick());
	}

	TEST_F(FieldLabel, SettlesWhenNothingChanges) {
		EXPECT_FALSE(label->shouldTick());

		input->setValue(2.);
		EXPECT_TRUE(label->shouldTick());
		tick(window);
		EXPECT_FALSE(label->shouldTick());

		hover();
		EXPECT_FALSE(label->shouldTick());
	}
}
