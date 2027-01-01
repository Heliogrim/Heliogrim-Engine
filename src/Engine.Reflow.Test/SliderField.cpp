#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>

#include "DeathProbe.hpp"
#include "SliderFixture.hpp"
#include "TestWindowManager.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		namespace keys = ::hg::engine::input::key;

		struct Sent {
			InputChangePhase phase = InputChangePhase::eCommit;
			f64 value = 0.;
			f64 number = 0.;
		};

		struct SliderField :
			public ReflowModule::SliderFixture<Sent> {
			sptr<uikit::SliderField> field = makeSliderField();
			void SetUp() override;

			[[nodiscard]] sptr<SliderTrack> sliderTrack() const override;

			/** Limits and the listener that records, for the field in place. */
			void wire();

			/** A fresh field in place of the last one. */
			void rebuild();

			void show(const f64 value_);

			// Text in the focused number, not committed
			void type(const StringView text_);

			[[nodiscard]] f64 position() const;

			/** Drops every owner of the field while shut_ cancels its gesture and looks at it as it dies. */
			void shutAndDrop(const std::function<void(uikit::SliderField&)>& shut_);
		};
	}

	TEST_F(SliderField, TrackPressDropsTypedText) {

		show(20.);
		type("77");

		press(0.5);
		release(0.5);
		tick(window);

		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_EQ(field->value(), 50.);
		EXPECT_EQ(field->number()->value(), 50.);
		EXPECT_FALSE(field->number()->isEditing());
		EXPECT_FALSE(field->isEditing());
	}

	TEST_F(SliderField, HandleDragStartsAtTypedText) {

		show(20.);
		type("77");

		press(0.2);
		EXPECT_EQ(field->value(), 77.);
		drag(0.3);
		EXPECT_NEAR(field->value(), 87., 1e-4);
		EXPECT_NEAR(field->number()->value(), 87., 1e-4);

		::hg::discard = key(keys::escape);

		EXPECT_EQ(field->value(), 77.);
		EXPECT_EQ(field->number()->value(), 77.);
	}

	TEST_F(SliderField, BothPartsShowOneValue) {

		show(20.);
		type("30");
		::hg::discard = key(keys::enter);
		tick(window);

		EXPECT_EQ(field->value(), 30.);
		EXPECT_EQ(field->slider()->value(), 30.);
		EXPECT_NEAR(position(), 0.3, 1e-6);

		sent.clear();
		press(0.3);
		drag(0.5);
		drag(0.7);
		release(0.7);

		ASSERT_EQ(sent.size(), 3u);
		EXPECT_NEAR(sent[0].number, 50., 1e-4);
		EXPECT_NEAR(sent[1].number, 70., 1e-4);
		for (const auto& step : sent) {
			EXPECT_EQ(step.value, step.number);
		}
	}

	TEST_F(SliderField, ValueAboveSpanIsKept) {

		field->setLimits(0., 1000.);
		field->setSpan(math::dvec2 { 0., 100. });
		show(500.);

		press(1.);
		release(1.);

		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(field->value(), 500.);
		EXPECT_EQ(field->number()->value(), 500.);

		// Typed above the span only is valid, the handle goes to the end
		show(20.);
		type("500");
		::hg::discard = key(keys::enter);
		tick(window);

		EXPECT_EQ(field->value(), 500.);
		EXPECT_TRUE(field->message().empty());
		EXPECT_EQ(position(), 1.);
	}

	TEST_F(SliderField, ResetIsOneCommit) {

		field->setDefaultValue(SomeVal<f64>(50.));
		show(20.);
		ASSERT_TRUE(field->isChanged());

		press(0.2);
		drag(0.4);
		sent.clear();
		field->reset();

		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent.back().phase, InputChangePhase::eCommit);
		EXPECT_EQ(field->value(), 50.);
		EXPECT_EQ(field->number()->value(), 50.);
		EXPECT_EQ(field->slider()->value(), 50.);
		EXPECT_FALSE(field->isChanged());
	}

	TEST_F(SliderField, CancelLeavesNoDot) {

		field->setDefaultValue(SomeVal<f64>(20.));
		show(20.);

		press(0.2);
		drag(0.4);
		ASSERT_TRUE(field->isChanged());
		EXPECT_NEAR(field->gestureDelta(), 20., 1e-4);

		::hg::discard = key(keys::escape);

		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
		EXPECT_FALSE(field->isChanged());
		EXPECT_EQ(field->gestureDelta(), 0.);
	}

	TEST_F(SliderField, NoDefaultIsNeverChanged) {

		show(20.);
		EXPECT_FALSE(field->isChanged());

		press(0.2);
		drag(0.4);
		release(0.4);

		ASSERT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_FALSE(field->isChanged());
	}

	TEST_F(SliderField, InvalidTextKeepsTheSlider) {

		show(20.);
		type("200");
		::hg::discard = key(keys::enter);
		tick(window);

		EXPECT_FALSE(field->message().empty());
		EXPECT_NEAR(position(), 0.2, 1e-6);
		EXPECT_EQ(field->value(), 20.);
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(SliderField, TabOrder) {

		const auto handle = field->slider()->track()->handle(0u);

		router.focus(window, handle);
		::hg::discard = key(keys::tab);
		EXPECT_TRUE(field->number()->state().isFocus());
		EXPECT_FALSE(field->isFocusable());

		field->setReadOnly(true);
		tick(window);

		EXPECT_FALSE(handle->isFocusable());
		::hg::discard = key(keys::tab);
		EXPECT_TRUE(field->number()->state().isFocus());
		EXPECT_FALSE(handle->state().isFocus());
	}

	TEST_F(SliderField, LabelClickFocusesTheNumber) {

		// The provider unparents its old child, which must not be the field in the row by then
		provider->setChild(makeSpacer(UikitComponentNames::sliderGap));
		const auto row = makeFieldRow("Label", field);
		// Without a font the name has no extent of its own
		size(row->label()->labelText(), 10.F);
		provider->setChild(row);
		provider->cascadeContextChange(false);
		tick(window);
		// Widget::focus goes through the manager
		TestWindowManager::install(window);

		const auto click = [&] {
			router.focus(window, window);
			tick(window);
			const auto& layout = row->label()->labelText()->getLayoutState();
			const auto at = layout.layoutOffset + layout.layoutSize / 2.F;
			for (const auto down : { true, false }) {
				::hg::discard = mouse(
					static_cast<s32>(at.x),
					static_cast<s32>(at.y),
					down,
					::hg::engine::input::mouse::left
				);
			}
			return field->number()->state().isFocus();
		};
		// As Tab: a read-only number takes the focus, a disabled or missing one does not
		const auto asked = [&] {
			router.focus(window, window);
			field->onLabelClick();
			return field->number()->state().isFocus();
		};

		EXPECT_TRUE(click());

		field->disable();
		EXPECT_FALSE(click());
		EXPECT_FALSE(asked());
		field->enable();

		field->onBindingMissing(attr::InputData::value, true);
		EXPECT_FALSE(click());
		EXPECT_FALSE(asked());
		field->onBindingMissing(attr::InputData::value, false);

		field->setReadOnly(true);
		EXPECT_TRUE(asked());

		TestWindowManager::uninstall(window);
	}

	TEST_F(SliderField, BoundValueKeepsThePressedHandle) {

		Signal<f64> signal { 20. };
		bindSlot<attr::InputData::value>(*field, signal.source());
		runBindings();
		tick(window);
		ASSERT_EQ(field->slider()->value(), 20.);
		ASSERT_EQ(field->number()->value(), 20.);

		press(0.2);
		signal.set(60.);
		runBindings();
		tick(window);

		EXPECT_EQ(field->slider()->value(), 60.);
		EXPECT_EQ(field->number()->value(), 60.);

		drag(0.3);

		EXPECT_NEAR(field->value(), 70., 1e-4);
		EXPECT_NEAR(field->gestureDelta(), 10., 1e-4);

		::hg::discard = key(keys::escape);

		EXPECT_EQ(field->value(), 60.);
	}

	TEST_F(SliderField, CancelledDragIsMixedAgain) {

		show(20.);
		field->setMixed(true);
		tick(window);

		press(0.2);
		drag(0.4);
		ASSERT_FALSE(field->isMixed());
		ASSERT_FALSE(field->slider()->isMixed());

		::hg::discard = key(keys::escape);
		tick(window);

		EXPECT_TRUE(field->isMixed());
		EXPECT_TRUE(field->slider()->isMixed());
		EXPECT_TRUE(field->number()->isMixed());
		EXPECT_EQ(field->gestureDelta(), 0.);
		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
	}

	TEST_F(SliderField, TypedValueEndsMixed) {

		show(20.);
		field->setMixed(true);
		tick(window);
		ASSERT_TRUE(field->slider()->isMixed());

		type("30");
		::hg::discard = key(keys::enter);
		tick(window);

		EXPECT_FALSE(field->isMixed());
		EXPECT_FALSE(field->slider()->isMixed());
		EXPECT_EQ(field->slider()->value(), 30.);
		EXPECT_EQ(field->number()->value(), 30.);
	}

	TEST_F(SliderField, StepZeroKeepsTheNumberStep) {

		const auto step = [this] {
			return field->number()->getDataAttributes().valueOf<attr::InputData::step>();
		};

		field->setStep(0.5);
		ASSERT_EQ(step(), 0.5);

		field->setStep(0.);

		EXPECT_EQ(step(), 0.5);
	}

	TEST_F(SliderField, LocksOutliveADroppingHandler) {

		struct Row {
			const char* name;
			void (*lock)(uikit::SliderField&);
			bool scrub;
		};

		constexpr auto disable = [](uikit::SliderField& field_) { field_.disable(); };
		constexpr auto readOnly = [](uikit::SliderField& field_) { field_.setReadOnly(true); };
		constexpr auto missing = [](uikit::SliderField& field_) {
			field_.onBindingMissing(attr::InputData::value, true);
		};

		// A binding that goes missing during a scrub is a known bug of InputFloat, so it has no row
		constexpr Row rows[] {
			{ "disable in a drag", disable, false },
			{ "disable in a scrub", disable, true },
			{ "read-only in a drag", readOnly, false },
			{ "read-only in a scrub", readOnly, true },
			{ "binding missing in a drag", missing, false }
		};

		for (const auto& [name, lock, scrub] : rows) {
			SCOPED_TRACE(name);
			rebuild();
			show(20.);
			if (scrub) {
				field->number()->scrubBy(20.F, 0u);
				ASSERT_TRUE(field->number()->isScrubbing());

			} else {
				press(0.2);
				drag(0.4);
			}

			shutAndDrop(lock);
			then = {};
		}
	}

	/**/

	namespace {
		void SliderField::SetUp() {

			RouterFixture::SetUp();

			auto theme = sliderTheme();
			theme.addComponentStyle(UikitComponentNames::sliderNumber, sized(60.F, 28.F));
			mountThemed(field, ::hg::move(theme));

			wire();
		}

		void SliderField::wire() {

			field->setLimits(0., 100.);
			::hg::discard = field->onInputChange(
				[this](ref<const InputChangeEvent> event_) {
					sent.emplace_back(event_.phase, field->value(), field->number()->value());
					if (then) {
						then(event_.phase);
					}
					return EventResponse::eUnhandled;
				}
			);
		}

		void SliderField::rebuild() {

			field = uikit::makeSliderField();
			provider->setChild(field);
			provider->cascadeContextChange(false);
			tick(window);
			wire();
			sent.clear();
		}

		sptr<SliderTrack> SliderField::sliderTrack() const {
			return field->slider()->track();
		}

		void SliderField::show(const f64 value_) {
			field->setValue(value_);
			tick(window);
		}

		void SliderField::type(const StringView text_) {
			router.focus(window, field->number());
			text(text_);
		}

		f64 SliderField::position() const {
			return field->slider()->track()->position(0u);
		}

		void SliderField::shutAndDrop(const std::function<void(uikit::SliderField&)>& shut_) {
			const auto weak = wptr<uikit::SliderField> { field };
			auto shutAtDeath = false;
			::hg::discard = field->onInputChange(
				[probe = make_sptr<ReflowModule::DeathProbe>(
					[number = field->number()] { return not number->isEditable(); },
					shutAtDeath
				)](ref<const InputChangeEvent>) {
					return EventResponse::eUnhandled;
				}
			);
			then = [this](const InputChangePhase phase_) {
				if (phase_ == InputChangePhase::eCancel) {
					// Replaced, a provider has no empty state
					provider->setChild(makeSliderField());
					field = nullptr;
				}
			};

			const auto raw = field.get();
			shut_(*raw);

			EXPECT_EQ(count(InputChangePhase::eCancel), 1);
			EXPECT_TRUE(weak.expired());
			EXPECT_TRUE(shutAtDeath);
		}
	}

	TEST_F(SliderField, ResetSendsNothingForAMissingBinding) {

		field->setDefaultValue(SomeVal<f64>(50.));
		show(20.);
		field->onBindingMissing(attr::InputData::value, true);
		sent.clear();

		field->reset();

		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(field->value(), 20.);
	}

	TEST_F(SliderField, FactoryPassesUnitAndScale) {

		const auto made = uikit::makeSliderField("cm", uikit::SliderScale::eLog);
		made->setLimits(1., 100.);
		made->setValue(10.);

		EXPECT_EQ(made->number()->unitText()->getText(), "cm");
		EXPECT_NEAR(made->slider()->track()->position(0u), 0.5, 1e-6);
	}
}
