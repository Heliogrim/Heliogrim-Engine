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
			f64 value = 0.;
			f64 delta = 0.;
		};

		struct Slider :
			public ReflowModule::SliderFixture<Sent> {
			sptr<uikit::Slider> slider = makeSlider();
			void SetUp() override;

			[[nodiscard]] sptr<SliderTrack> sliderTrack() const override;

			void listen();

			/** Puts a fresh slider in place, its limits and span set ahead of the first tick. */
			void rebuild(const SliderScale scale_, ref<const math::dvec2> limits_, ref<const math::dvec2> span_);

			void show(const f64 value_);

			[[nodiscard]] f64 position() const;

			/** Drops every owner of the slider, as a handler which closes its panel does. */
			void drop();
		};
	}

	TEST_F(Slider, OneGestureOneCommit) {

		show(10.);

		press(0.1);
		drag(0.2);
		drag(0.3);
		drag(0.4);
		release(0.4);

		EXPECT_EQ(count(InputChangePhase::eLive), 3);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_EQ(count(InputChangePhase::eCancel), 0);
		EXPECT_DOUBLE_EQ(slider->value(), 40.);
		EXPECT_DOUBLE_EQ(sent.back().delta, 30.);
		EXPECT_EQ(slider->gestureDelta(), 0.);
	}

	TEST_F(Slider, CancelRestoresTheValue) {

		const auto escape = [this] { ::hg::discard = key(::hg::engine::input::key::escape); };
		const auto settle = [this] { slider->settleEdit(); };
		const std::function<void()> cancels[] { escape, settle };

		// 7 does not survive the way through its position, 33.3 does
		for (const auto start : { 33.3, 7. }) {
			for (const auto& cancel : cancels) {

				show(start);
				sent.clear();

				press(start / 100.);
				drag(0.6);
				ASSERT_GT(slider->value(), 50.);

				cancel();

				EXPECT_EQ(slider->value(), start);
				EXPECT_EQ(count(InputChangePhase::eCancel), 1);
				EXPECT_EQ(count(InputChangePhase::eCommit), 0);
				EXPECT_FALSE(slider->isDragging());
				release(0.6);
			}
		}
	}

	TEST_F(Slider, DragBackToTheStartIsExact) {

		// 7 / 100 * 100 is not 7, so only the kept value passes
		show(7.);

		press(0.07);
		drag(0.6);
		drag(0.07);

		EXPECT_EQ(slider->value(), 7.);
		EXPECT_EQ(sent.back().phase, InputChangePhase::eLive);
		release(0.07);
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);
		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
	}

	TEST_F(Slider, ClickOnTheHandleSendsNothing) {

		show(33.3);

		press(0.333);
		release(0.333);

		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(slider->value(), 33.3);

		// The same handle does send once it is moved
		press(0.333);
		drag(0.5);
		release(0.5);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
	}

	TEST_F(Slider, KeysStepAndStop) {

		show(99.5);
		press(0.995);
		release(0.995);

		tap(::hg::engine::input::key::right);
		EXPECT_EQ(slider->value(), 100.);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);

		tap(::hg::engine::input::key::right);
		EXPECT_EQ(sent.size(), 1u);

		show(20.);
		sent.clear();

		tap(::hg::engine::input::key::right);
		EXPECT_EQ(slider->value(), 21.);
		ASSERT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_EQ(sent.back().delta, 1.);
		EXPECT_DOUBLE_EQ(position(), 0.21);

		tap(::hg::engine::input::key::home);
		EXPECT_EQ(slider->value(), 0.);
		tap(::hg::engine::input::key::end);
		EXPECT_EQ(slider->value(), 100.);
		EXPECT_EQ(count(InputChangePhase::eCommit), 3);

		::hg::discard = slider->getDataAttributes().update<attr::InputData::step>(5.);
		show(20.);
		tap(::hg::engine::input::key::right);
		EXPECT_EQ(slider->value(), 25.);
		tap(::hg::engine::input::key::left);
		EXPECT_EQ(slider->value(), 20.);
	}

	TEST_F(Slider, EmptyLimitsSendNothing) {

		::hg::discard = slider->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 50., 50. });
		show(7.);

		press(0.);
		drag(0.6);
		EXPECT_DOUBLE_EQ(position(), 0.);
		release(0.6);
		tick(window);

		for (const auto keycode : {
			::hg::engine::input::key::right,
			::hg::engine::input::key::left,
			::hg::engine::input::key::home,
			::hg::engine::input::key::end
		}) {
			tap(keycode);
		}

		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(slider->value(), 7.);
		EXPECT_DOUBLE_EQ(position(), 0.);
	}

	TEST_F(Slider, NewLimitsDuringASilentDragShow) {

		show(0.);

		// Below the lower limit, the drag is on but has no step to send
		press(0.);
		drag(-0.3);
		ASSERT_TRUE(slider->isDragging());

		::hg::discard = slider->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { -100., 100. });
		tick(window);
		release(-0.3);

		EXPECT_TRUE(sent.empty());
		EXPECT_DOUBLE_EQ(position(), 0.5);
	}

	TEST_F(Slider, CallsOutliveADroppingHandler) {

		struct Row {
			const char* name;
			void (*call)(uikit::Slider&);
			InputChangePhase ends;
			bool disables;
		};

		constexpr Row rows[] {
			{ "disable", [](uikit::Slider& slider_) { slider_.disable(); }, InputChangePhase::eCancel, true },
			{ "read-only", [](uikit::Slider& slider_) { slider_.setReadOnly(true); }, InputChangePhase::eCancel, true },
			{
				"binding missing",
				[](uikit::Slider& slider_) { slider_.onBindingMissing(attr::InputData::value, true); },
				InputChangePhase::eCancel,
				true
			},
			{ "reset", [](uikit::Slider& slider_) { slider_.reset(); }, InputChangePhase::eCommit, false },
			{ "settle edit", [](uikit::Slider& slider_) { slider_.settleEdit(); }, InputChangePhase::eCancel, false }
		};

		auto disabledAtDeath = false;
		for (const auto& [name, call, ends, disables] : rows) {
			SCOPED_TRACE(name);
			rebuild(SliderScale::eLinear, { 0., 100. }, { 0., 100. });
			slider->setDefaultValue(Some(f64 { 25. }));
			show(10.);
			press(0.1);
			drag(0.4);

			const auto weak = wptr<uikit::Slider> { slider };
			const auto track = slider->track();
			disabledAtDeath = false;
			auto probe = make_sptr<ReflowModule::DeathProbe>(trackDisabled(track), disabledAtDeath);
			// Dies with the listeners, so with the slider
			::hg::discard = slider->onInputChange(
				[probe = std::move(probe)](ref<const InputChangeEvent>) {
					return EventResponse::eUnhandled;
				}
			);
			then = [this, track, ends](const InputChangePhase phase_) {
				if (phase_ == InputChangePhase::eCancel) {
					// Ahead of the base, which writes to the slider after its style
					EXPECT_FALSE(track->styleStates() & InteractiveStateFlagBits::eDisable);
				}
				if (phase_ == ends) {
					drop();
				}
			};

			const auto raw = slider.get();
			call(*raw);
			then = {};

			EXPECT_EQ(count(ends), 1);
			EXPECT_TRUE(weak.expired());
			// Only a slider which holds itself is still there when its track is disabled
			EXPECT_EQ(disabledAtDeath, disables);
		}
	}

	TEST_F(Slider, AHandlerMayDropTheSliderInADrag) {

		show(10.);
		const auto weak = wptr<uikit::Slider> { slider };
		const auto x = xAt(0.4);
		const auto y = midY();
		then = [this](const InputChangePhase) {
			drop();
		};

		press(0.1);
		drag(0.4);
		EXPECT_TRUE(weak.expired());

		::hg::discard = mouse(x, y, false, ::hg::engine::input::mouse::left);
		EXPECT_EQ(sent.size(), 1u);
	}

	TEST_F(Slider, AHandlerMayDropTheSliderOnAKey) {

		show(10.);
		press(0.1);
		release(0.1);
		const auto weak = wptr<uikit::Slider> { slider };
		then = [this](const InputChangePhase) {
			drop();
		};

		::hg::discard = key(::hg::engine::input::key::right);

		EXPECT_TRUE(weak.expired());
		EXPECT_EQ(sent.size(), 1u);
	}

	TEST_F(Slider, BoundValueWaitsForTheDrag) {

		Signal<f64> signal { 10. };
		bindSlot<attr::InputData::value>(*slider, signal.source());
		runBindings();
		ASSERT_EQ(slider->value(), 10.);
		ASSERT_DOUBLE_EQ(position(), 0.1);

		press(0.1);
		drag(0.4);
		signal.set(80.);
		runBindings();

		EXPECT_DOUBLE_EQ(slider->value(), 40.);

		release(0.4);
		runBindings();

		EXPECT_EQ(slider->value(), 80.);
		EXPECT_DOUBLE_EQ(position(), 0.8);
	}

	TEST_F(Slider, ResetIsOneCommit) {

		slider->setDefaultValue(Some(f64 { 25. }));
		show(60.);
		ASSERT_TRUE(slider->isChanged());

		slider->reset();

		EXPECT_EQ(slider->value(), 25.);
		EXPECT_EQ(sent.size(), 1u);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_FALSE(slider->isChanged());

		// A drag in progress ends without a cancel of its own
		sent.clear();
		press(0.25);
		drag(0.5);
		slider->reset();

		EXPECT_EQ(slider->value(), 25.);
		EXPECT_FALSE(slider->isDragging());
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_EQ(count(InputChangePhase::eCancel), 0);

		// A default outside the limits is committed at the limit
		slider->setDefaultValue(Some(f64 { 150. }));
		slider->reset();
		EXPECT_EQ(slider->value(), 100.);
	}

	TEST_F(Slider, NoDefaultIsNeverChanged) {

		show(60.);

		EXPECT_FALSE(slider->isChanged());
		slider->reset();
		EXPECT_EQ(slider->value(), 60.);
		EXPECT_TRUE(sent.empty());

		// With a default the same value is changed
		slider->setDefaultValue(Some(f64 { 25. }));
		EXPECT_TRUE(slider->isChanged());
	}

	TEST_F(Slider, ValueAboveSpanIsKept) {

		rebuild(SliderScale::eLog, { 0., std::numeric_limits<f32>::max() }, { 0.1, 320. });
		show(500.);
		EXPECT_EQ(position(), 1.);

		press(1.);
		release(1.);
		tap(::hg::engine::input::key::right);
		tap(::hg::engine::input::key::end);
		press(1.);
		drag(1.2);
		release(1.2);

		EXPECT_EQ(slider->value(), 500.);
		EXPECT_TRUE(sent.empty());

		press(1.);
		drag(0.8);
		EXPECT_LT(slider->value(), 320.);
		drag(1.);
		release(1.);

		EXPECT_EQ(slider->value(), 500.);
		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);

		tap(::hg::engine::input::key::left);
		EXPECT_NEAR(slider->value(), 295.19, 0.01);
	}

	TEST_F(Slider, ZeroOnLogCanGoUp) {

		rebuild(SliderScale::eLog, { 0., std::numeric_limits<f32>::max() }, { 0.1, 320. });
		show(0.);

		press(0.);
		release(0.);
		tap(::hg::engine::input::key::right);

		EXPECT_NEAR(slider->value(), 0.1084, 1e-4);
	}

	TEST_F(Slider, EndGoesToTheLimit) {

		rebuild(SliderScale::eLinear, { 0., 200. }, { 0., 100. });
		show(100.);

		press(1.);
		release(1.);
		tap(::hg::engine::input::key::right);
		EXPECT_TRUE(sent.empty());

		tap(::hg::engine::input::key::end);
		EXPECT_EQ(slider->value(), 200.);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
	}

	TEST_F(Slider, EndOnAnEndlessLimitStopsAtTheSpan) {

		rebuild(SliderScale::eLinear, { 0., std::numeric_limits<f32>::max() }, { 0., 100. });
		show(20.);

		press(0.2);
		release(0.2);
		tap(::hg::engine::input::key::end);

		EXPECT_EQ(slider->value(), 100.);
	}

	TEST_F(Slider, HomeOnAnEndlessLimitStopsAtTheSpan) {

		rebuild(SliderScale::eLinear, { -std::numeric_limits<f32>::max(), 200. }, { 0., 100. });
		show(50.);

		press(0.5);
		release(0.5);
		tap(::hg::engine::input::key::home);
		EXPECT_EQ(slider->value(), 0.);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);

		show(-20.);
		sent.clear();
		tap(::hg::engine::input::key::home);
		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(slider->value(), -20.);
	}

	TEST_F(Slider, ValueWhichIsNotFiniteIsNotSent) {

		for (const auto start : { std::numeric_limits<f64>::infinity(), std::numeric_limits<f64>::quiet_NaN() }) {
			rebuild(SliderScale::eLinear, { 0., 100. }, { 0., 100. });
			show(start);

			press(0.2);
			drag(0.5);
			::hg::discard = key(::hg::engine::input::key::escape);
			release(0.5);

			for (const auto keycode : {
				::hg::engine::input::key::right,
				::hg::engine::input::key::left,
				::hg::engine::input::key::home,
				::hg::engine::input::key::end
			}) {
				tap(keycode);
			}

			EXPECT_TRUE(sent.empty());
			EXPECT_EQ(std::isnan(slider->value()), std::isnan(start));
			EXPECT_FALSE(std::isfinite(slider->value()));
		}
	}

	TEST_F(Slider, EmptySpanSendsNothing) {

		rebuild(SliderScale::eLinear, { 0., 100. }, { 50., 50. });
		show(20.);

		press(0.2);
		release(0.2);
		for (const auto keycode : {
			::hg::engine::input::key::right,
			::hg::engine::input::key::left,
			::hg::engine::input::key::home,
			::hg::engine::input::key::end
		}) {
			tap(keycode);
		}

		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(slider->value(), 20.);
	}

	TEST_F(Slider, NarrowedValueAtTheLimitSendsNothing) {

		// As f32, 0.1 reads as slightly more than the f64 limit
		rebuild(SliderScale::eLinear, { 0.1, 100. }, { 0.1, 100. });
		::hg::discard = slider->getDataAttributes().update<attr::InputData::precision>(InputFloatPrecision::eF32);
		show(static_cast<f64>(0.1F));

		press(0.);
		release(0.);
		tap(::hg::engine::input::key::left);
		tap(::hg::engine::input::key::home);

		EXPECT_TRUE(sent.empty());
	}

	TEST_F(Slider, NarrowedDragAndResetSendTheF32) {

		rebuild(SliderScale::eLinear, { 0., 0.7 }, { 0., 0.7 });
		::hg::discard = slider->getDataAttributes().update<attr::InputData::precision>(InputFloatPrecision::eF32);
		show(0.);

		press(0.);
		drag(0.3);
		release(0.3);

		ASSERT_FALSE(sent.empty());
		EXPECT_GT(sent.back().value, 0.);
		EXPECT_EQ(sent.back().value, static_cast<f64>(static_cast<f32>(sent.back().value)));

		slider->setDefaultValue(Some(f64 { 0.1 }));
		slider->reset();

		EXPECT_EQ(slider->value(), static_cast<f64>(0.1F));
		EXPECT_FALSE(slider->isChanged());

		// A default outside the limits compares as the value reset() sends
		slider->setDefaultValue(Some(f64 { 5. }));
		slider->reset();

		EXPECT_FALSE(slider->isChanged());
	}

	TEST_F(Slider, NarrowedValueStaysInsideTheLimits) {

		// As f32, 0.1 reads as slightly more than the f64 limit
		rebuild(SliderScale::eLinear, { 0., 0.1 }, { 0., 0.1 });
		::hg::discard = slider->getDataAttributes().update<attr::InputData::precision>(InputFloatPrecision::eF32);
		show(0.);

		press(0.);
		drag(1.);
		release(1.);
		EXPECT_EQ(slider->value(), 0.1);

		show(0.05);
		sent.clear();
		tap(::hg::engine::input::key::end);
		EXPECT_EQ(slider->value(), 0.1);
		tap(::hg::engine::input::key::end);
		EXPECT_EQ(sent.size(), 1u);

		slider->setDefaultValue(Some(f64 { 0.1 }));
		slider->reset();
		EXPECT_EQ(slider->value(), 0.1);
		EXPECT_FALSE(slider->isChanged());

		// The f32 a binding reads back is at the limit too
		show(static_cast<f64>(0.1F));
		sent.clear();
		tap(::hg::engine::input::key::end);
		EXPECT_TRUE(sent.empty());
		EXPECT_FALSE(slider->isChanged());
	}

	TEST_F(Slider, MixedReportsTheDelta) {

		show(20.);
		slider->setMixed(true);
		tick(window);

		press(0.2);
		drag(0.5);

		EXPECT_FALSE(slider->isMixed());
		EXPECT_EQ(sent.back().delta, 30.);

		::hg::discard = key(::hg::engine::input::key::escape);

		EXPECT_TRUE(slider->isMixed());
		EXPECT_EQ(slider->value(), 20.);
		EXPECT_EQ(sent.back().delta, 0.);
		release(0.5);

		tap(::hg::engine::input::key::right);
		EXPECT_FALSE(slider->isMixed());
		EXPECT_EQ(sent.back().delta, 1.);
	}

	TEST_F(Slider, LocksCancelTheDrag) {

		struct Row {
			const char* name;
			void (*lock)(uikit::Slider&);
		};

		constexpr Row rows[] {
			{
				"disable",
				[](uikit::Slider& slider_) { slider_.disable(); }
			},
			{
				"read-only",
				[](uikit::Slider& slider_) { slider_.setReadOnly(true); }
			},
			{
				"binding missing",
				[](uikit::Slider& slider_) { slider_.onBindingMissing(attr::InputData::value, true); }
			}
		};

		for (const auto& [name, lock] : rows) {
			SCOPED_TRACE(name);
			rebuild(SliderScale::eLinear, { 0., 100. }, { 0., 100. });
			show(10.);
			press(0.1);
			drag(0.4);

			const auto handle = slider->track()->handle(0u);
			ASSERT_TRUE(handle->state().isFocus());
			lock(*slider);
			tick(window);
			EXPECT_TRUE(handle->state().isFocus());
			EXPECT_EQ(slider->value(), 10.);
			EXPECT_EQ(count(InputChangePhase::eCancel), 1);
			EXPECT_FALSE(slider->isDragging());
			release(0.4);

			// A press gives neither focus nor drag
			rebuild(SliderScale::eLinear, { 0., 100. }, { 0., 100. });
			show(10.);
			lock(*slider);
			tick(window);
			press(0.1);
			drag(0.4);

			EXPECT_FALSE(slider->track()->handle(0u)->state().isFocus());
			EXPECT_FALSE(slider->isDragging());
			EXPECT_TRUE(sent.empty());
			release(0.4);
		}
	}

	/**/

	namespace {
		void Slider::SetUp() {

			RouterFixture::SetUp();

			mountThemed(slider, sliderTheme());

			::hg::discard = slider->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 100. });
			listen();
		}

		sptr<SliderTrack> Slider::sliderTrack() const {
			return slider->track();
		}

		void Slider::listen() {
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

		void Slider::rebuild(
			const SliderScale scale_,
			ref<const math::dvec2> limits_,
			ref<const math::dvec2> span_
		) {
			slider = makeSlider(scale_);
			::hg::discard = slider->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { limits_ });
			slider->setSpan(span_);
			provider->setChild(slider);
			provider->cascadeContextChange(false);
			tick(window);
			listen();
			sent.clear();
		}

		void Slider::show(const f64 value_) {
			slider->setValue(value_);
			tick(window);
		}

		f64 Slider::position() const {
			return slider->track()->position(0u);
		}

		void Slider::drop() {
			// Replaced, a provider has no empty state
			provider->setChild(makeSlider());
			slider = nullptr;
		}
	}
}
