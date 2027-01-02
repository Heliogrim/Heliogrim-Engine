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
			math::dvec2 value {};
		};

		struct RangeField :
			public ReflowModule::SliderFixture<Sent> {
			sptr<uikit::RangeField> field = makeRangeField();
			void SetUp() override;

			[[nodiscard]] sptr<SliderTrack> sliderTrack() const override;

			/** Limits and the listener that records, for the field in place. */
			void wire();

			/** A fresh field in place of the last one. */
			void rebuild();

			void show(const f64 low_, const f64 high_);

			// Text in the focused number, not committed
			void type(const u32 end_, const StringView text_);

			/** Types and commits. */
			void enter(const u32 end_, const StringView text_);

			// Presses the number and moves dx_ to the side, the button stays down
			void scrubNumber(const u32 end_, const s32 dx_);

			void releaseNumber(const u32 end_, const s32 dx_);

			void expectValue(const f64 low_, const f64 high_) const;

			/** Drops every owner of the field while shut_ cancels its gesture and looks at it as it dies. */
			void shutAndDrop(const std::function<void(uikit::RangeField&)>& shut_);
		};
	}

	TEST_F(RangeField, NumbersFollowTheHandles) {

		show(20., 60.);
		expectValue(20., 60.);

		press(0.2);
		drag(0.4);
		EXPECT_NEAR(field->number(0u)->value(), 40., 1e-4);
		EXPECT_EQ(field->number(1u)->value(), 60.);
		// The limits follow each live step
		const auto limits = field->number(1u)->getDataAttributes().valueOf<attr::InputData::limits>();
		EXPECT_NEAR(limits.x, 40., 1e-4);
		EXPECT_EQ(limits.y, 100.);
		release(0.4);

		EXPECT_NEAR(field->value().x, 40., 1e-4);
		EXPECT_EQ(field->value().y, 60.);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
	}

	TEST_F(RangeField, LowAboveHighIsInvalid) {

		show(20., 60.);
		enter(0u, "70");

		EXPECT_TRUE(field->message().starts_with("Must be between 0 and 60."));
		expectValue(20., 60.);
		EXPECT_DOUBLE_EQ(field->slider()->track()->position(0u), 0.2);
		EXPECT_TRUE(sent.empty());

		enter(1u, "80");
		enter(0u, "70");

		EXPECT_TRUE(field->message().empty());
		expectValue(70., 80.);
	}

	TEST_F(RangeField, ARefusedTextCommitsOnceTheOtherEndFits) {

		show(20., 60.);
		enter(0u, "70");
		enter(1u, "80");

		ASSERT_EQ(sent.size(), 2u);
		EXPECT_EQ(sent[0u].value, (math::dvec2 { 20., 80. }));
		EXPECT_EQ(sent[1u].value, (math::dvec2 { 70., 80. }));
		EXPECT_EQ(count(InputChangePhase::eCommit), 2);
		EXPECT_TRUE(field->message().empty());
		EXPECT_FALSE(field->number(0u)->isDirty());
		expectValue(70., 80.);
	}

	TEST_F(RangeField, ATextWhichStillDoesNotFitNamesTheNewLimits) {

		show(20., 60.);
		enter(0u, "70");
		enter(1u, "65");

		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent.back().value, (math::dvec2 { 20., 65. }));
		EXPECT_TRUE(field->number(0u)->isDirty());
		EXPECT_TRUE(field->message().starts_with("Must be between 0 and 65."));
		expectValue(20., 65.);
	}

	TEST_F(RangeField, ALiveStepCommitsNoRefusedText) {

		show(20., 60.);
		enter(0u, "70");

		scrubNumber(1u, 3000);
		ASSERT_GT(count(InputChangePhase::eLive), 0);
		ASSERT_GT(field->value().y, 70.);
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);
		EXPECT_EQ(field->value().x, 20.);
		EXPECT_TRUE(field->number(0u)->isDirty());

		releaseNumber(1u, 3000);
		EXPECT_EQ(field->value().x, 70.);
		EXPECT_EQ(count(InputChangePhase::eCommit), 2);
	}

	TEST_F(RangeField, ADisablingListenerOfTheFirstCommitGetsNoSecond) {

		show(20., 60.);
		enter(0u, "70");
		then = [this](const InputChangePhase) { field->disable(); };
		enter(1u, "80");

		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_FALSE(field->number(0u)->isDirty());
		expectValue(20., 80.);
	}

	TEST_F(RangeField, TheFirstCommitMayDropTheField) {

		show(20., 60.);
		enter(0u, "70");

		const auto weak = wptr<uikit::RangeField> { field };
		then = [this](const InputChangePhase) {
			// Replaced, a provider has no empty state
			provider->setChild(makeRangeField());
			field = nullptr;
			then = {};
		};
		type(1u, "80");
		// Without the router, which holds the path of a key, only the handler holds the field
		const auto high = field->number(1u);
		high->settleEdit();

		// The dropped field was not shut and, held by its handler, still commits its low text
		EXPECT_EQ(count(InputChangePhase::eCommit), 2);
		EXPECT_TRUE(weak.expired());
	}

	TEST_F(RangeField, ShownTextOfTheOtherEndIsAccepted) {

		field->setLimits(0., 1.);
		for (const auto& [end, text] : { std::pair { 0.002F, "0.002" }, std::pair { 0.123456F, "0.12346" } }) {
			show(static_cast<f64>(end), static_cast<f64>(end));
			ASSERT_EQ(numberText(static_cast<f64>(end), InputFloatPrecision::eF32), text);

			enter(0u, text);

			EXPECT_TRUE(field->message().empty()) << text;
			EXPECT_LE(field->value().x, field->value().y) << text;
		}
	}

	TEST_F(RangeField, AStepAndAScrubStopAtTheHighEnd) {

		// The shown text 0.7 lies above the float
		constexpr auto high = static_cast<f64>(0.7F);
		field->setLimits(0., 1.);
		show(static_cast<f64>(0.2F), high);

		field->number(0u)->stepBy(true, false, true);
		expectValue(high, high);

		show(static_cast<f64>(0.2F), high);
		sent.clear();
		scrubNumber(0u, 300);
		::hg::discard = move(
			static_cast<float>(field->number(0u)->getLayoutState().layoutOffset.x) + 400.F,
			static_cast<float>(field->number(0u)->getLayoutState().layoutOffset.y) + 5.F,
			::hg::engine::input::mouse::left
		);

		EXPECT_EQ(count(InputChangePhase::eLive), 1);
		EXPECT_EQ(field->gestureDelta().x, high - static_cast<f64>(0.2F));
		releaseNumber(0u, 300);

		for (const auto& event : sent) {
			EXPECT_LE(event.value.x, event.value.y);
		}
		expectValue(high, high);
	}

	TEST_F(RangeField, AStepAndAScrubStopAtTheLowEnd) {

		// The shown text 0.1 lies below the float
		constexpr auto low = static_cast<f64>(0.1F);
		field->setLimits(0., 1.);
		show(low, 0.5);

		field->number(1u)->stepBy(false, false, true);
		expectValue(low, low);

		show(low, 0.5);
		sent.clear();
		scrubNumber(1u, -300);
		releaseNumber(1u, -300);

		EXPECT_FALSE(sent.empty());
		for (const auto& event : sent) {
			EXPECT_LE(event.value.x, event.value.y);
		}
		expectValue(low, low);
	}

	TEST_F(RangeField, CancelRestoresAReversedValue) {

		show(70., 30.);
		scrubNumber(0u, -50);
		ASSERT_LE(field->value().x, 30.);

		field->number(0u)->settleEdit();

		expectValue(70., 30.);
	}

	TEST_F(RangeField, AnEndPastTheLimitsHoldsTheOtherAtTheLimit) {

		show(20., -10.);
		enter(0u, "0");

		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent.back().value, (math::dvec2 { 0., -10. }));

		show(150., 160.);
		sent.clear();
		enter(1u, "100");

		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent.back().value, (math::dvec2 { 150., 100. }));
	}

	TEST_F(RangeField, ADragOfTheHighNumberIsItsDelta) {

		show(20., 60.);
		scrubNumber(1u, 300);

		EXPECT_EQ(field->gestureDelta().x, 0.);
		EXPECT_GT(field->gestureDelta().y, 0.);
		EXPECT_EQ(field->gestureDelta().y, field->value().y - 60.);
	}

	TEST_F(RangeField, CallsOutliveADroppingHandler) {

		struct Row {
			const char* name;
			void (*call)(uikit::RangeField&);
		};

		constexpr Row rows[] {
			{ "set value", [](uikit::RangeField& field_) { field_.setValue(math::dvec2 { 10., 30. }); } },
			{ "settle edit", [](uikit::RangeField& field_) { field_.settleEdit(); } }
		};

		for (const auto& [name, call] : rows) {
			SCOPED_TRACE(name);
			rebuild();
			show(20., 60.);
			press(0.6);
			drag(0.8);

			const auto weak = wptr<uikit::RangeField> { field };
			then = [this](const InputChangePhase) {
				provider->setChild(makeRangeField());
				field = nullptr;
				then = {};
			};
			const auto raw = field.get();
			call(*raw);

			EXPECT_TRUE(weak.expired());
		}
	}

	TEST_F(RangeField, HighBelowLowIsInvalid) {

		show(20., 60.);
		enter(1u, "10");

		EXPECT_TRUE(field->message().starts_with("Must be between 20 and 100."));
		expectValue(20., 60.);
	}

	TEST_F(RangeField, TrackPressDropsTypedText) {

		for (const auto end : { 0u, 1u }) {
			show(20., 60.);
			type(end, "33");
			sent.clear();

			// The high handle is the near one
			press(0.5);
			release(0.5);
			tick(window);

			EXPECT_EQ(count(InputChangePhase::eCommit), 1);
			expectValue(20., 50.);
			EXPECT_FALSE(field->number(end)->isEditing());
			EXPECT_FALSE(field->isEditing());
		}
	}

	TEST_F(RangeField, HandleDragStartsAtTypedText) {

		show(20., 60.);
		type(0u, "30");

		press(0.2);
		expectValue(30., 60.);
		drag(0.3);
		EXPECT_NEAR(field->value().x, 40., 1e-4);
		EXPECT_NEAR(field->number(0u)->value(), 40., 1e-4);
		EXPECT_NEAR(field->gestureDelta().x, 10., 1e-4);
		EXPECT_EQ(field->gestureDelta().y, 0.);

		::hg::discard = key(keys::escape);

		expectValue(30., 60.);
	}

	TEST_F(RangeField, ResetIsOneCommit) {

		field->setDefaultValue(SomeVal<math::dvec2>(math::dvec2 { 20., 60. }));
		// The default of the high end lies below the limits the high number has here
		show(70., 80.);
		ASSERT_TRUE(field->isChanged());

		press(0.7);
		drag(0.75);
		sent.clear();
		field->reset();

		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent.back().phase, InputChangePhase::eCommit);
		expectValue(20., 60.);
		EXPECT_FALSE(field->isChanged());
	}

	TEST_F(RangeField, TabOrder) {

		show(20., 60.);
		router.focus(window, field->slider()->track()->handle(0u));

		::hg::discard = key(keys::tab);
		EXPECT_TRUE(field->slider()->track()->handle(1u)->state().isFocus());
		::hg::discard = key(keys::tab);
		EXPECT_TRUE(field->number(0u)->state().isFocus());
		::hg::discard = key(keys::tab);
		EXPECT_TRUE(field->number(1u)->state().isFocus());
		EXPECT_FALSE(field->isFocusable());
	}

	TEST_F(RangeField, LabelClickFocusesTheLowNumber) {

		TestWindowManager::install(window);

		router.focus(window, window);
		field->onLabelClick();
		EXPECT_TRUE(field->number(0u)->state().isFocus());

		TestWindowManager::uninstall(window);
	}

	TEST_F(RangeField, ReversedValueIsShownAndAnEntryOrdersIt) {

		show(70., 30.);

		expectValue(70., 30.);
		EXPECT_TRUE(field->message().empty());
		// Nothing typed, nothing written
		router.focus(window, field->number(0u));
		router.focus(window, field->number(1u));
		router.focus(window, window);
		tick(window);
		expectValue(70., 30.);
		EXPECT_TRUE(field->message().empty());
		EXPECT_TRUE(sent.empty());

		enter(0u, "50");
		EXPECT_TRUE(field->message().starts_with("Must be between 0 and 30."));
		expectValue(70., 30.);

		enter(0u, "25");
		EXPECT_TRUE(field->message().empty());
		expectValue(25., 30.);
	}

	TEST_F(RangeField, OpenTextIsJudgedByTheLimitsAtCommit) {

		show(20., 60.);
		type(0u, "50");
		field->setValue(math::dvec2 { 20., 40. });
		tick(window);
		::hg::discard = key(keys::enter);
		tick(window);

		EXPECT_TRUE(field->message().starts_with("Must be between 0 and 40."));
		expectValue(20., 40.);
		EXPECT_TRUE(sent.empty());

		field->setValue(math::dvec2 { 20., 80. });
		tick(window);
		::hg::discard = key(keys::enter);
		tick(window);

		EXPECT_TRUE(field->message().empty());
		expectValue(50., 80.);
	}

	TEST_F(RangeField, AnEndWhichIsNotFiniteIsNoLimit) {

		constexpr auto inf = std::numeric_limits<f64>::infinity();
		show(20., inf);
		EXPECT_EQ(field->number(0u)->getDataAttributes().valueOf<attr::InputData::limits>().y, 100.);

		show(std::numeric_limits<f64>::quiet_NaN(), 60.);
		EXPECT_EQ(field->number(1u)->getDataAttributes().valueOf<attr::InputData::limits>().x, 0.);
	}

	TEST_F(RangeField, EndsMayBeTypedEqual) {

		// The float next to 0.1 lies above it
		constexpr auto tenth = static_cast<f64>(0.1F);
		field->setLimits(0., 1.);
		show(tenth, 0.5);
		enter(1u, "0.1");

		EXPECT_TRUE(field->message().empty());
		expectValue(tenth, tenth);
	}

	TEST_F(RangeField, BoundValueKeepsThePressedHandle) {

		Signal<math::dvec2> signal { math::dvec2 { 20., 60. } };
		bindSlot<attr::InputData::value>(*field, signal.source());
		runBindings();
		tick(window);
		expectValue(20., 60.);

		press(0.2);
		signal.set(math::dvec2 { 40., 90. });
		runBindings();
		tick(window);
		EXPECT_EQ(field->number(0u)->value(), 40.);
		EXPECT_EQ(field->number(0u)->getDataAttributes().valueOf<attr::InputData::limits>().y, 90.);

		drag(0.3);
		EXPECT_NEAR(field->value().x, 50., 1e-4);
		EXPECT_EQ(field->value().y, 90.);
	}

	TEST_F(RangeField, MixedIsPerEnd) {

		show(20., 60.);
		field->setMixed(1u, true);
		EXPECT_TRUE(field->isMixed());
		EXPECT_FALSE(field->number(0u)->isMixed());

		press(0.6);
		drag(0.8);
		EXPECT_FALSE(field->isMixed());
		::hg::discard = key(keys::escape);
		EXPECT_TRUE(field->number(1u)->isMixed());
		EXPECT_FALSE(field->number(0u)->isMixed());

		enter(1u, "70");
		EXPECT_FALSE(field->isMixed());
	}

	TEST_F(RangeField, LocksOutliveADroppingHandler) {

		struct Row {
			const char* name;
			void (*lock)(uikit::RangeField&);
		};

		constexpr Row rows[] {
			{
				"disable",
				[](uikit::RangeField& field_) { field_.disable(); }
			},
			{
				"read-only",
				[](uikit::RangeField& field_) { field_.setReadOnly(true); }
			},
			{
				"binding missing",
				[](uikit::RangeField& field_) { field_.onBindingMissing(attr::InputData::value, true); }
			}
		};

		for (const auto& [name, lock] : rows) {
			SCOPED_TRACE(name);
			rebuild();
			show(20., 60.);
			press(0.6);
			drag(0.8);

			shutAndDrop(lock);
			then = {};
		}
	}

	/**/

	namespace {
		void RangeField::SetUp() {

			RouterFixture::SetUp();

			auto theme = sliderTheme();
			theme.addComponentStyle(UikitComponentNames::sliderNumber, sized(60.F, 28.F));
			mountThemed(field, ::hg::move(theme));

			wire();
		}

		void RangeField::wire() {

			field->setLimits(0., 100.);
			::hg::discard = field->onInputChange(
				[this](ref<const InputChangeEvent> event_) {
					sent.emplace_back(event_.phase, field != nullptr ? field->value() : math::dvec2 {});
					if (then) {
						then(event_.phase);
					}
					return EventResponse::eUnhandled;
				}
			);
		}

		void RangeField::rebuild() {

			field = uikit::makeRangeField();
			provider->setChild(field);
			provider->cascadeContextChange(false);
			tick(window);
			wire();
			sent.clear();
		}

		sptr<SliderTrack> RangeField::sliderTrack() const {
			return field->slider()->track();
		}

		void RangeField::show(const f64 low_, const f64 high_) {
			field->setValue(math::dvec2 { low_, high_ });
			tick(window);
		}

		void RangeField::type(const u32 end_, const StringView text_) {
			router.focus(window, field->number(end_));
			text(text_);
		}

		void RangeField::enter(const u32 end_, const StringView text_) {
			// Focused anew, the text is selected and replaced
			router.focus(window, window);
			type(end_, text_);
			::hg::discard = key(keys::enter);
			tick(window);
		}

		void RangeField::scrubNumber(const u32 end_, const s32 dx_) {

		const auto& layout = field->number(end_)->getLayoutState();
		const auto x = static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x / 2.F);
		const auto y = static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y / 2.F);

		::hg::discard = mouse(x, y, true, ::hg::engine::input::mouse::left);
		::hg::discard = move(
			static_cast<float>(x + dx_),
			static_cast<float>(y),
			::hg::engine::input::mouse::left
		);
	}

	void RangeField::releaseNumber(const u32 end_, const s32 dx_) {

		const auto& layout = field->number(end_)->getLayoutState();
		const auto x = static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x / 2.F);
		const auto y = static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y / 2.F);

		::hg::discard = mouse(x + dx_, y, false, ::hg::engine::input::mouse::left);
		tick(window);
	}

		void RangeField::expectValue(const f64 low_, const f64 high_) const {
			EXPECT_EQ(field->value(), (math::dvec2 { low_, high_ }));
			EXPECT_EQ(field->slider()->value(), (math::dvec2 { low_, high_ }));
			EXPECT_EQ(field->number(0u)->value(), low_);
			EXPECT_EQ(field->number(1u)->value(), high_);
		}

		void RangeField::shutAndDrop(const std::function<void(uikit::RangeField&)>& shut_) {
			const auto weak = wptr<uikit::RangeField> { field };
			auto shutAtDeath = false;
			::hg::discard = field->onInputChange(
				[probe = make_sptr<ReflowModule::DeathProbe>(
					[low = field->number(0u), high = field->number(1u)] {
						return not low->isEditable() && not high->isEditable();
					},
					shutAtDeath
				)](
				ref<const InputChangeEvent>
			) {
					return EventResponse::eUnhandled;
				}
			);
			then = [this](const InputChangePhase phase_) {
				if (phase_ == InputChangePhase::eCancel) {
					// Replaced, a provider has no empty state
					provider->setChild(makeRangeField());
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

	TEST_F(RangeField, ShownTextOfTheOtherEndIsAcceptedAtDoublePrecision) {

		field->setPrecision(InputFloatPrecision::eF64);
		field->setLimits(0., 1.);

		// Eight digits round the first value up and the second one down, each typed into the other end
		for (const auto& [value, text, into] : {
			std::tuple { 0.123456789, "0.12345679", 0u },
			std::tuple { 0.123451234, "0.12345123", 1u }
		}) {
			SCOPED_TRACE(text);
			show(value, value);
			ASSERT_EQ(numberText(value, InputFloatPrecision::eF64), text);

			enter(into, text);

			EXPECT_TRUE(field->message().empty());
			EXPECT_LE(field->value().x, field->value().y);
		}
	}

	TEST_F(RangeField, ResetSendsNothingForAMissingBinding) {

		field->setDefaultValue(SomeVal<math::dvec2>(math::dvec2 { 30., 70. }));
		show(20., 60.);
		field->onBindingMissing(attr::InputData::value, true);
		sent.clear();

		field->reset();

		EXPECT_TRUE(sent.empty());
		expectValue(20., 60.);
	}

	TEST_F(RangeField, FactoryPassesUnitAndScale) {

		const auto made = uikit::makeRangeField("cm", uikit::SliderScale::eLog);
		made->setLimits(1., 100.);
		made->setValue(math::dvec2 { 10., 10. });

		EXPECT_EQ(made->number(0u)->unitText()->getText(), "cm");
		EXPECT_EQ(made->number(1u)->unitText()->getText(), "cm");
		EXPECT_NEAR(made->slider()->track()->position(0u), 0.5, 1e-6);
	}
}
