#include "pch.h"

/**/

#include "DeathProbe.hpp"
#include "SliderFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		struct Sent {
			InputChangePhase phase = InputChangePhase::eCommit;
			math::dvec2 value {};
			math::dvec2 delta {};
		};

		struct RangeSlider :
			public ReflowModule::SliderFixture<Sent> {
			sptr<uikit::RangeSlider> slider = makeRangeSlider();
			void SetUp() override;

			[[nodiscard]] sptr<SliderTrack> sliderTrack() const override;

			/** Puts the slider under the provider, with the limits and the listener. */
			void attach(ref<const math::dvec2> limits_);

			/** The eCancel listener drops every owner, the probe dies with the slider. */
			[[nodiscard]] wptr<uikit::RangeSlider> dropOnCancel(bool& disabledAtDeath_);

			void show(const f64 low_, const f64 high_);

			/** Focus without a change, the press is on the handle itself. */
			void focus(const f64 position_, const s32 offset_ = 0);

			void expectValue(const f64 low_, const f64 high_) const;
		};
	}

	TEST_F(RangeSlider, EqualHandlesPartAgain) {

		struct Case {
			f64 both;
			f64 press;
			s32 offset;
			f64 drag;
			u32 moved;
		};

		constexpr Case cases[] {
			{ 0., 0., 0, 0.3, 1u },
			{ 100., 1., 0, 0.7, 0u },
			{ 50., 0.5, -2, 0.3, 0u },
			{ 50., 0.5, 2, 0.7, 1u }
		};

		for (const auto& entry : cases) {
			SCOPED_TRACE(testing::Message() << entry.both << " offset " << entry.offset);

			show(entry.both, entry.both);
			sent.clear();

			press(entry.press, entry.offset);
			drag(entry.drag);
			release(entry.drag);

			const auto value = slider->value();
			if (entry.moved == 0u) {
				EXPECT_LT(value.x, entry.both);
				EXPECT_EQ(value.y, entry.both);

			} else {
				EXPECT_EQ(value.x, entry.both);
				EXPECT_GT(value.y, entry.both);
			}
			EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		}
	}

	TEST_F(RangeSlider, HandlesTouchAndStop) {

		show(20., 60.);
		press(0.2);
		drag(0.9);
		// The fill follows the drag
		tick(window);
		EXPECT_EQ((*slider->track()->children())[1]->getLayoutState().layoutSize.x, 0.F);
		release(0.9);
		expectValue(60., 60.);

		show(55., 60.);
		focus(0.55);
		tap(::hg::engine::input::key::right, ::hg::engine::input::mod::ctrl);
		expectValue(60., 60.);

		show(55., 60.);
		focus(0.6);
		tap(::hg::engine::input::key::left, ::hg::engine::input::mod::ctrl);
		expectValue(55., 55.);

		show(20., 60.);
		focus(0.6);
		tap(::hg::engine::input::key::home);
		expectValue(20., 20.);
		tap(::hg::engine::input::key::end);
		expectValue(20., 100.);
	}

	TEST_F(RangeSlider, NarrowingDoesNotCrossTheOtherHandle) {

		::hg::discard = slider->getDataAttributes().update<attr::InputData::precision>(InputFloatPrecision::eF32);
		// The nearest f32 lies above it
		show(20., 60.7);

		press(0.2);
		drag(0.9);
		release(0.9);

		expectValue(60.7, 60.7);
	}

	TEST_F(RangeSlider, FillIsBetweenTheHandles) {

		show(20., 60.);

		const auto fill = (*slider->track()->children())[1];
		const auto left = slider->track()->getLayoutState().layoutOffset.x;
		EXPECT_EQ(fill->getLayoutState().layoutOffset.x, left + 26.F);
		EXPECT_EQ(fill->getLayoutState().layoutSize.x, 40.F);

		press(0.6);
		drag(0.8);
		tick(window);
		EXPECT_EQ(fill->getLayoutState().layoutSize.x, 60.F);
	}

	TEST_F(RangeSlider, PressOnTheOtherHandleKeepsTheDrag) {

		show(20., 60.);
		focus(0.2);

		press(0.7);
		drag(0.8);
		release(0.8);

		expectValue(20., 80.);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_EQ(count(InputChangePhase::eCancel), 0);
	}

	TEST_F(RangeSlider, GestureDeltaIsPerHandle) {

		show(20., 60.);
		press(0.6);
		drag(0.7);
		release(0.7);

		ASSERT_FALSE(sent.empty());
		EXPECT_DOUBLE_EQ(sent.back().delta.x, 0.);
		EXPECT_DOUBLE_EQ(sent.back().delta.y, 10.);
		EXPECT_EQ(slider->gestureDelta(), (math::dvec2 { 0., 0. }));
	}

	TEST_F(RangeSlider, CancelRestoresBoth) {

		show(20., 60.);
		press(0.2);
		drag(0.4);
		ASSERT_GT(slider->value().x, 30.);

		tap(::hg::engine::input::key::escape);

		expectValue(20., 60.);
		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);
		EXPECT_FALSE(slider->isDragging());
	}

	TEST_F(RangeSlider, TabGoesLowThenHigh) {

		show(20., 60.);

		tap(::hg::engine::input::key::tab);
		tap(::hg::engine::input::key::right);
		expectValue(21., 60.);

		tap(::hg::engine::input::key::tab);
		tap(::hg::engine::input::key::right);
		expectValue(21., 61.);
	}

	TEST_F(RangeSlider, ReversedValueIsShownAndTheFirstChangeOrdersIt) {

		show(60., 20.);
		expectValue(60., 20.);
		EXPECT_EQ(slider->track()->position(0u), slider->track()->position(1u));
		EXPECT_DOUBLE_EQ(slider->track()->position(0u), 0.6);

		// Nothing to change, nothing is rewritten
		focus(0.6, 2);
		tap(::hg::engine::input::key::left);
		expectValue(60., 20.);
		EXPECT_TRUE(sent.empty());

		// A cancel brings the value back as it came
		press(0.6, -2);
		drag(0.3);
		tap(::hg::engine::input::key::escape);
		expectValue(60., 20.);

		press(0.6, -2);
		drag(0.3);
		release(0.3);
		EXPECT_LT(slider->value().x, 60.);
		EXPECT_EQ(slider->value().y, 60.);

		show(60., 20.);
		focus(0.6, 2);
		tap(::hg::engine::input::key::right);
		expectValue(60., 61.);
	}

	TEST_F(RangeSlider, MixedIsPerHandle) {

		show(20., 60.);
		slider->setDefaultValue(math::dvec2 { 20., 60. });
		EXPECT_FALSE(slider->isChanged());

		slider->setMixed(1u, true);
		EXPECT_TRUE(slider->isChanged());
		EXPECT_EQ(slider->track()->handle(0u)->component, UikitComponentNames::sliderHandle);
		EXPECT_EQ(slider->track()->handle(1u)->component, UikitComponentNames::sliderHandleMixed);

		// The other handle leaves it mixed
		press(0.2);
		drag(0.3);
		release(0.3);
		slider->setDefaultValue(slider->value());
		EXPECT_TRUE(slider->isChanged());

		// A cancel brings it back, a commit ends it
		press(0.6);
		drag(0.8);
		tap(::hg::engine::input::key::escape);
		EXPECT_TRUE(slider->isChanged());

		press(0.6);
		drag(0.8);
		release(0.8);
		slider->setDefaultValue(slider->value());
		EXPECT_FALSE(slider->isChanged());
	}

	TEST_F(RangeSlider, ResetOrdersTheDefault) {

		show(20., 60.);
		slider->setDefaultValue(math::dvec2 { 70., 30. });

		slider->reset();

		expectValue(70., 70.);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_FALSE(slider->isChanged());
	}

	TEST_F(RangeSlider, AnEndWhichIsNotFiniteTakesNoGesture) {

		show(std::numeric_limits<f64>::quiet_NaN(), 60.);

		tap(::hg::engine::input::key::tab);
		tap(::hg::engine::input::key::right);
		EXPECT_TRUE(sent.empty());

		tap(::hg::engine::input::key::tab);
		tap(::hg::engine::input::key::right);
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_DOUBLE_EQ(slider->value().y, 61.);
		EXPECT_EQ(sent.back().delta.x, 0.);
	}

	TEST_F(RangeSlider, LocksOutliveADroppingHandler) {

		struct Row {
			const char* name;
			void (*lock)(uikit::RangeSlider&);
		};

		constexpr Row rows[] {
			{
				"disable",
				[](uikit::RangeSlider& slider_) { slider_.disable(); }
			},
			{
				"read-only",
				[](uikit::RangeSlider& slider_) { slider_.setReadOnly(true); }
			},
			{
				"binding missing",
				[](uikit::RangeSlider& slider_) { slider_.onBindingMissing(attr::InputData::value, true); }
			}
		};

		auto disabledAtDeath = false;
		for (const auto& [name, lock] : rows) {
			SCOPED_TRACE(name);
			slider = makeRangeSlider();
			attach({ 0., 100. });
			sent.clear();
			show(20., 60.);
			press(0.6);
			drag(0.8);

			disabledAtDeath = false;
			const auto weak = dropOnCancel(disabledAtDeath);
			// The listener reads the slider it drops, ahead of the drop
			const auto raw = slider.get();
			lock(*raw);
			then = {};

			EXPECT_EQ(count(InputChangePhase::eCancel), 1);
			EXPECT_EQ(sent.back().value, (math::dvec2 { 20., 60. }));
			EXPECT_TRUE(weak.expired());
			EXPECT_TRUE(disabledAtDeath);
		}
	}

	TEST_F(RangeSlider, ValuesAboveTheSpanAreKept) {

		show(70., 90.);
		slider->setSpan(math::dvec2 { 0., 50. });

		EXPECT_EQ(slider->track()->position(0u), 1.);
		EXPECT_EQ(slider->track()->position(1u), 1.);
		press(1.);
		release(1.);
		expectValue(70., 90.);
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(RangeSlider, BoundValueShowsUnderAPressAndWaitsForADrag) {

		Signal<math::dvec2> signal { math::dvec2 { 20., 60. } };
		bindSlot<attr::InputData::value>(*slider, signal.source());
		runBindings();
		tick(window);

		press(0.2);
		signal.set(math::dvec2 { 30., 60. });
		runBindings();
		tick(window);
		expectValue(30., 60.);
		EXPECT_DOUBLE_EQ(slider->track()->position(0u), 0.3);

		// The press lives on: the handle follows by the way the pointer goes
		drag(0.4);
		EXPECT_TRUE(slider->isDragging());
		EXPECT_DOUBLE_EQ(slider->value().x, 50.);
		signal.set(math::dvec2 { 10., 80. });
		runBindings();
		expectValue(50., 60.);

		release(0.4);
		runBindings();
		expectValue(10., 80.);
	}

	TEST_F(RangeSlider, LogScaleMapsBothHandles) {

		slider = makeRangeSlider(SliderScale::eLog);
		attach({ 1., 100. });
		show(10., 100.);
		EXPECT_DOUBLE_EQ(slider->track()->position(0u), 0.5);

		press(0.5);
		drag(0.75);
		release(0.75);

		EXPECT_NEAR(slider->value().x, 31.62, 0.5);
		EXPECT_EQ(slider->value().y, 100.);
	}

	TEST_F(RangeSlider, KeysPartEqualHandles) {

		show(50., 50.);
		tap(::hg::engine::input::key::tab);
		tap(::hg::engine::input::key::right);
		EXPECT_TRUE(sent.empty());
		tap(::hg::engine::input::key::left);
		expectValue(49., 50.);

		show(50., 50.);
		tap(::hg::engine::input::key::tab);
		tap(::hg::engine::input::key::left);
		expectValue(50., 50.);
		tap(::hg::engine::input::key::right);
		expectValue(50., 51.);
	}

	TEST_F(RangeSlider, ReversedValueAgainstTheDefaultIsChanged) {

		show(60., 20.);
		slider->setDefaultValue(math::dvec2 { 60., 60. });
		EXPECT_TRUE(slider->isChanged());

		slider->reset();
		expectValue(60., 60.);
		EXPECT_FALSE(slider->isChanged());

		// An unordered default, as given and ordered
		slider->setDefaultValue(math::dvec2 { 70., 30. });
		show(70., 30.);
		EXPECT_FALSE(slider->isChanged());
		show(70., 70.);
		EXPECT_FALSE(slider->isChanged());
	}

	TEST_F(RangeSlider, AnEndWhichIsNotFiniteDoesNotLimitTheOther) {

		constexpr auto nan = std::numeric_limits<f64>::quiet_NaN();
		constexpr auto inf = std::numeric_limits<f64>::infinity();

		for (const auto high : { nan, -inf }) {
			SCOPED_TRACE(testing::Message() << "high " << high);
			show(20., high);

			press(0.2);
			drag(0.7);
			release(0.7);
			EXPECT_DOUBLE_EQ(slider->value().x, 70.);
			tap(::hg::engine::input::key::end);
			EXPECT_DOUBLE_EQ(slider->value().x, 100.);
			EXPECT_FALSE(std::isfinite(slider->value().y));
		}

		for (const auto low : { nan, inf }) {
			SCOPED_TRACE(testing::Message() << "low " << low);
			show(low, 60.);

			press(0.6);
			drag(0.3);
			release(0.3);
			EXPECT_DOUBLE_EQ(slider->value().y, 30.);
			tap(::hg::engine::input::key::home);
			EXPECT_DOUBLE_EQ(slider->value().y, 0.);
			EXPECT_FALSE(std::isfinite(slider->value().x));
		}
	}

	/**/

	namespace {
		void RangeSlider::SetUp() {

			RouterFixture::SetUp();

			useTheme(sliderTheme());
			mount(provider);
			attach({ 0., 100. });
		}

		sptr<SliderTrack> RangeSlider::sliderTrack() const {
			return slider->track();
		}

		void RangeSlider::attach(ref<const math::dvec2> limits_) {

			// Before the first tick, a log scale takes no limit of zero
			::hg::discard = slider->getDataAttributes().update<attr::InputData::limits>(limits_);
			provider->setChild(slider);
			provider->cascadeContextChange(false);
			tick(window);

			::hg::discard = slider->onInputChange(
				[this](ref<const InputChangeEvent> event_) {
					sent.emplace_back(event_.phase, slider->value(), slider->gestureDelta());
					if (then) {
						then(event_.phase);
					}
					return EventResponse::eUnhandled;
				}
			);
		}

		wptr<uikit::RangeSlider> RangeSlider::dropOnCancel(bool& disabledAtDeath_) {

			auto probe = make_sptr<ReflowModule::DeathProbe>(trackDisabled(slider->track()), disabledAtDeath_);
			::hg::discard = slider->onInputChange(
				[probe = std::move(probe)](ref<const InputChangeEvent>) {
					return EventResponse::eUnhandled;
				}
			);
			then = [this](const InputChangePhase phase_) {
				if (phase_ == InputChangePhase::eCancel) {
					// Replaced, a provider has no empty state
					provider->setChild(makeRangeSlider());
					slider = nullptr;
				}
			};
			return slider;
		}

		void RangeSlider::show(const f64 low_, const f64 high_) {
			slider->setValue(math::dvec2 { low_, high_ });
			tick(window);
		}

		void RangeSlider::focus(const f64 position_, const s32 offset_) {
			press(position_, offset_);
			release(position_, offset_);
			tick(window);
		}

		void RangeSlider::expectValue(const f64 low_, const f64 high_) const {
			EXPECT_DOUBLE_EQ(slider->value().x, low_);
			EXPECT_DOUBLE_EQ(slider->value().y, high_);
		}
	}

	TEST_F(RangeSlider, ResetSendsNothingForAMissingBinding) {

		slider->setDefaultValue(math::dvec2 { 30., 70. });
		show(20., 60.);
		slider->onBindingMissing(attr::InputData::value, true);
		sent.clear();

		slider->reset();

		EXPECT_TRUE(sent.empty());
		expectValue(20., 60.);
	}
}
