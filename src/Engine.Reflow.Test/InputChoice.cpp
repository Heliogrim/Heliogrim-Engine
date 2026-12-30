#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/HorizontalLayout.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/InputCheckbox.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/InputSegment.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/InputSwitch.hpp>

#include "RouterFixture.hpp"
#include "SegmentMarks.hpp"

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
	namespace choiceKeys = ::hg::engine::input::key;

	struct SegmentChoice {
		using input_type = uikit::InputSegment;
		using value_type = u32;

		constexpr static value_type off = 0u;
		constexpr static value_type on = 2u;
		constexpr static auto pickKey = choiceKeys::right;

		[[nodiscard]] static sptr<input_type> make() {
			return uikit::makeInputSegment(Vector<String> { "A", "B", "C" });
		}

		/** The third item. */
		[[nodiscard]] static sptr<Widget> target(ref<input_type> input_) {
			const auto& row = *input_.getContent()->children();
			return (*row[1]->children())[5];
		}

		[[nodiscard]] static bool shows(ref<input_type> input_, const value_type value_) {
			const auto selected = input_.getContent()->selected();
			return selected.has_value() && selected.value() == value_;
		}

		[[nodiscard]] static bool showsMixed(ref<input_type> input_) {
			return not input_.getContent()->selected().has_value();
		}

		[[nodiscard]] static bool showsNoMark(ref<input_type> input_) {
			return not input_.getContent()->selected().has_value();
		}
	};

	struct CheckboxChoice {
		using input_type = uikit::InputCheckbox;
		using value_type = bool;

		constexpr static value_type off = false;
		constexpr static value_type on = true;
		constexpr static auto pickKey = choiceKeys::space;

		[[nodiscard]] static sptr<input_type> make() {
			return uikit::makeInputCheckbox(uikit::CheckboxStyle::eTick, "Label");
		}

		[[nodiscard]] static sptr<Widget> target(ref<input_type> input_) {
			return (*input_.getContent()->children())[0];
		}

		[[nodiscard]] static bool shows(ref<input_type> input_, const value_type value_) {
			return input_.getContent()->state() == (value_ ? uikit::CheckState::eOn : uikit::CheckState::eOff);
		}

		[[nodiscard]] static bool showsMixed(ref<input_type> input_) {
			return input_.getContent()->state() == uikit::CheckState::eMixed;
		}

		[[nodiscard]] static bool showsNoMark(ref<input_type> input_) {
			return input_.getContent()->state() == uikit::CheckState::eOff;
		}
	};

	struct SwitchChoice {
		using input_type = uikit::InputSwitch;
		using value_type = bool;

		constexpr static value_type off = false;
		constexpr static value_type on = true;
		constexpr static auto pickKey = choiceKeys::space;

		[[nodiscard]] static sptr<input_type> make() {
			return uikit::makeInputSwitch();
		}

		[[nodiscard]] static sptr<Widget> target(ref<input_type> input_) {
			return (*input_.getContent()->children())[1];
		}

		[[nodiscard]] static bool shows(ref<input_type> input_, const value_type value_) {
			return input_.getContent()->isOn() == value_ && knob(input_) == String { uikit::UikitComponentNames::toggleKnob };
		}

		[[nodiscard]] static bool showsMixed(ref<input_type> input_) {
			return knob(input_) == String { uikit::UikitComponentNames::checkboxMixed };
		}

		[[nodiscard]] static bool showsNoMark(ref<input_type> input_) {
			return knob(input_) == String { uikit::UikitComponentNames::checkboxGlyphOff };
		}

		[[nodiscard]] static String knob(ref<input_type> input_) {
			const auto row = Cast<uikit::HorizontalLayout>((*input_.getContent()->children())[1]);
			return Cast<uikit::Surface>((*row->children())[1])->component;
		}
	};

	template <class Choice_>
	class InputChoice :
		public RouterFixture {
	public:
		using value_type = typename Choice_::value_type;

	public:
		sptr<typename Choice_::input_type> input;
		sptr<Leaf> before;
		sptr<Leaf> after;
		Opt<value_type> polled = SomeVal<value_type>(Choice_::on);
		u32 changes = 0u;

	public:
		void SetUp() override {
			RouterFixture::SetUp();

			input = Choice_::make();
			size(input->getContent(), 100.F);
			before = make_sptr<Leaf>("before", &log);
			before->focusable = true;
			size(before, 20.F);
			after = make_sptr<Leaf>("after", &log);
			after->focusable = true;
			size(after, 20.F);

			a->clearChildren();
			a->addChild(before);
			a->addChild(input);
			a->addChild(after);
			auto scope = make_sptr<FocusScope>(FocusScopeKind::ePanel);
			mount(scope);
			scope->setContent(a);
			tick(window);

			input->onInputChange(
				[this](ref<const InputChangeEvent> event_) {
					EXPECT_EQ(event_.phase, InputChangePhase::eCommit);
					if (event_.phase == InputChangePhase::eCommit) {
						++changes;
					}
					return EventResponse::eHandled;
				}
			);
		}

	public:
		void clickTarget() {
			const auto& state = Choice_::target(*input)->getLayoutState();
			const auto x = static_cast<s32>(state.layoutOffset.x + 2.F);
			const auto y = static_cast<s32>(state.layoutOffset.y + 2.F);
			mouse(x, y, true, ::hg::engine::input::mouse::left);
			mouse(x, y, false, ::hg::engine::input::mouse::left);
		}

		void expectInputIgnored() {
			clickTarget();
			router.focus(window, input->getContent());
			key(Choice_::pickKey);
			router.focus(window, before);
			key('\t');

			EXPECT_EQ(window->getFocusTarget(), after);
			EXPECT_EQ(changes, 0u);
		}

		[[nodiscard]] bool visualDisabled() const {
			return static_cast<bool>(input->getContent()->styleStates() & InteractiveStateFlagBits::eDisable);
		}

		void bindPolled() {
			bindSlot<attr::InputData::value>(*input, poll<value_type>([this] { return std::as_const(polled); }));
			runBindings();
		}
	};

	using InputChoices = ::testing::Types<SegmentChoice, CheckboxChoice, SwitchChoice>;
	TYPED_TEST_SUITE(InputChoice, InputChoices);

	TYPED_TEST(InputChoice, BoundValueShowsWithoutEvent) {
		this->bindPolled();

		EXPECT_EQ(this->input->value(), TypeParam::on);
		EXPECT_TRUE(TypeParam::shows(*this->input, TypeParam::on));
		EXPECT_EQ(this->changes, 0u);
	}

	TYPED_TEST(InputChoice, PickSendsOneCommit) {
		this->clickTarget();

		EXPECT_EQ(this->changes, 1u);
		EXPECT_NE(this->input->value(), TypeParam::off);
		EXPECT_TRUE(TypeParam::shows(*this->input, this->input->value()));
	}

	TYPED_TEST(InputChoice, PickOnMixedEndsMixed) {
		this->input->setDefaultValue(Some(typename TypeParam::value_type { TypeParam::off }));
		this->input->setMixed(true);
		EXPECT_TRUE(this->input->isChanged());
		EXPECT_TRUE(TypeParam::showsMixed(*this->input));

		this->clickTarget();

		EXPECT_EQ(this->changes, 1u);
		EXPECT_FALSE(this->input->isMixed());
		EXPECT_EQ(this->input->value(), TypeParam::on);
		EXPECT_TRUE(TypeParam::shows(*this->input, TypeParam::on));
	}

	TYPED_TEST(InputChoice, MissingValueShowsNoMark) {
		this->bindPolled();

		this->polled = None;
		this->runBindings();

		EXPECT_FALSE(this->input->isEnabled());
		EXPECT_TRUE(TypeParam::showsNoMark(*this->input));
		EXPECT_EQ(this->changes, 0u);
	}

	TYPED_TEST(InputChoice, ResetSendsOneCommit) {
		this->input->setDefaultValue(Some(typename TypeParam::value_type { TypeParam::on }));
		this->input->setMixed(true);

		this->input->reset();

		EXPECT_EQ(this->changes, 1u);
		EXPECT_FALSE(this->input->isMixed());
		EXPECT_EQ(this->input->value(), TypeParam::on);
		EXPECT_TRUE(TypeParam::shows(*this->input, TypeParam::on));
	}

	TYPED_TEST(InputChoice, ResetWithoutDefaultDoesNothing) {
		this->input->setValue(TypeParam::on);
		this->input->setMixed(true);

		this->input->reset();

		EXPECT_EQ(this->changes, 0u);
		EXPECT_TRUE(this->input->isMixed());
		EXPECT_EQ(this->input->value(), TypeParam::on);
	}

	TYPED_TEST(InputChoice, ChangedNeedsDefault) {
		this->input->setValue(TypeParam::on);
		this->input->setMixed(true);
		EXPECT_FALSE(this->input->isChanged());

		this->input->setMixed(false);
		this->input->setDefaultValue(Some(typename TypeParam::value_type { TypeParam::off }));
		EXPECT_TRUE(this->input->isChanged());
	}

	TYPED_TEST(InputChoice, OneTabStop) {
		this->router.focus(this->window, this->before);

		this->key('\t');
		EXPECT_EQ(this->window->getFocusTarget(), this->input->getContent());
		this->key('\t');
		EXPECT_EQ(this->window->getFocusTarget(), this->after);
	}

	TYPED_TEST(InputChoice, DisabledIgnoresInput) {
		this->input->disable();

		this->expectInputIgnored();
	}

	TYPED_TEST(InputChoice, MissingIgnoresInput) {
		this->bindPolled();
		this->polled = None;
		this->runBindings();

		this->expectInputIgnored();
	}

	TYPED_TEST(InputChoice, ReadOnlyIgnoresInput) {
		this->input->setReadOnly(true);

		this->expectInputIgnored();
	}

	TYPED_TEST(InputChoice, MissingValueIsNotChanged) {
		this->input->setDefaultValue(Some(typename TypeParam::value_type { TypeParam::off }));
		this->bindPolled();
		EXPECT_TRUE(this->input->isChanged());

		this->polled = None;
		this->runBindings();

		EXPECT_FALSE(this->input->isChanged());
	}

	TYPED_TEST(InputChoice, MissingValueDoesNotReset) {
		this->input->setDefaultValue(Some(typename TypeParam::value_type { TypeParam::off }));
		this->bindPolled();
		this->polled = None;
		this->runBindings();
		const auto before = this->input->value();

		this->input->reset();

		EXPECT_EQ(this->changes, 0u);
		EXPECT_EQ(this->input->value(), before);
	}

	TYPED_TEST(InputChoice, RowLabelToggles) {
		this->input->onLabelClick();

		// A segment group has nothing to toggle
		const auto toggles = not std::is_same_v<TypeParam, SegmentChoice>;
		EXPECT_EQ(this->changes, toggles ? 1u : 0u);
		EXPECT_TRUE(TypeParam::shows(*this->input, toggles ? TypeParam::on : TypeParam::off));
	}

	// The next three neither click nor hover: the press mark would push the state into the visual once more
	TYPED_TEST(InputChoice, DisableReachesTheFocusedVisual) {
		this->router.focus(this->window, this->input->getContent());

		this->input->disable();
		this->key(TypeParam::pickKey);
		this->router.focus(this->window, this->before);
		this->key('\t');

		EXPECT_EQ(this->changes, 0u);
		EXPECT_EQ(this->window->getFocusTarget(), this->after);
	}

	TYPED_TEST(InputChoice, EnableReachesTheVisual) {
		this->input->disable();
		this->router.focus(this->window, this->input->getContent());

		this->input->enable();
		// Before the focus moves, which would push the state once more
		EXPECT_FALSE(this->visualDisabled());
		this->router.focus(this->window, this->before);
		this->key('\t');

		EXPECT_EQ(this->window->getFocusTarget(), this->input->getContent());
	}

	TYPED_TEST(InputChoice, EnableKeepsAReadOnlyVisualDisabled) {
		this->input->disable();
		this->input->setReadOnly(true);

		this->input->enable();

		EXPECT_TRUE(this->visualDisabled());
	}

	TYPED_TEST(InputChoice, RowLabelTurnsAMixedFieldOn) {
		this->input->setValue(TypeParam::on);
		this->input->setMixed(true);

		this->input->onLabelClick();

		// A segment group has nothing to toggle
		const auto toggles = not std::is_same_v<TypeParam, SegmentChoice>;
		EXPECT_EQ(this->changes, toggles ? 1u : 0u);
		EXPECT_EQ(this->input->isMixed(), not toggles);
		EXPECT_EQ(this->input->value(), TypeParam::on);
	}

	TYPED_TEST(InputChoice, RowLabelLeavesAFieldNotEditable) {
		this->input->setReadOnly(true);

		this->input->onLabelClick();

		EXPECT_EQ(this->changes, 0u);
		EXPECT_EQ(this->input->value(), TypeParam::off);
	}

	TEST(InputSegment, IndexPastTheEndSelectsNothing) {
		const auto input = uikit::makeInputSegment(Vector<String> { "A", "B", "C" });

		input->setValue(3u);

		EXPECT_EQ(input->value(), 3u);
		EXPECT_FALSE(input->getContent()->selected().has_value());
	}

	TEST(InputSegment, MixedValuesLineEveryValueWithoutAnEvent) {
		const auto input = uikit::makeInputSegment(Vector<String> { "A", "B", "C" });
		auto events = 0u;
		input->onInputChange(
			[&events](ref<const InputChangeEvent>) {
				++events;
				return EventResponse::eHandled;
			}
		);

		input->setMixedValues(Vector<u32> { 0u, 2u });
		input->tick();
		input->setMixed(true);

		EXPECT_TRUE(input->isMixed());
		EXPECT_FALSE(input->getContent()->selected().has_value());
		EXPECT_EQ(marksOf(input->getContent()), (Vector<u32> { 0u, 2u }));
		EXPECT_EQ(events, 0u);
	}

	TEST(InputSegment, TheEndOfMixedRemovesTheLinesForGood) {
		const auto ends = Vector<std::function<void(uikit::InputSegment&)>> {
			[](uikit::InputSegment& input_) { input_.getContent()->onChange(1u); },
			[](uikit::InputSegment& input_) { input_.reset(); },
			[](uikit::InputSegment& input_) { input_.setMixed(false); }
		};

		for (const auto& end : ends) {
			const auto input = uikit::makeInputSegment(Vector<String> { "A", "B", "C" });
			input->setDefaultValue(SomeVal<u32>(1u));
			input->setMixedValues(Vector<u32> { 0u, 2u });
			ASSERT_EQ(marksOf(input->getContent()), (Vector<u32> { 0u, 2u }));

			end(*input);

			EXPECT_EQ(marksOf(input->getContent()), (Vector<u32> {}));
			input->setMixed(true);
			EXPECT_EQ(marksOf(input->getContent()), (Vector<u32> {}));
		}
	}

	TEST(InputSegment, MissingValueShowsNoLine) {
		const auto input = uikit::makeInputSegment(Vector<String> { "A", "B", "C" });
		input->setMixedValues(Vector<u32> { 0u, 2u });
		ASSERT_EQ(marksOf(input->getContent()), (Vector<u32> { 0u, 2u }));

		input->onBindingMissing("value", true);

		EXPECT_EQ(marksOf(input->getContent()), (Vector<u32> {}));

		input->setMixedValues(Vector<u32> { 0u, 2u });

		EXPECT_EQ(marksOf(input->getContent()), (Vector<u32> {}));
	}

	TEST(InputSegment, LinesStayUntilTheCallerReplacesThem) {
		const auto input = uikit::makeInputSegment(Vector<String> { "A", "B", "C" });
		input->setMixedValues(Vector<u32> { 0u, 2u });

		input->setValue(1u);
		EXPECT_TRUE(input->isMixed());
		EXPECT_EQ(marksOf(input->getContent()), (Vector<u32> { 0u, 2u }));

		input->onBindingMissing("value", true);
		EXPECT_EQ(marksOf(input->getContent()), (Vector<u32> {}));
		input->onBindingMissing("value", false);
		EXPECT_EQ(marksOf(input->getContent()), (Vector<u32> { 0u, 2u }));

		input->setMixedValues({});
		EXPECT_EQ(marksOf(input->getContent()), (Vector<u32> {}));
	}
}
