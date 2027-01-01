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

			/** Puts a fresh slider in place, its limits set ahead of the first tick. */
			void rebuild();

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
			{ "reset", [](uikit::Slider& slider_) { slider_.reset(); }, InputChangePhase::eCommit, false },
			{ "settle edit", [](uikit::Slider& slider_) { slider_.settleEdit(); }, InputChangePhase::eCancel, false }
		};

		auto disabledAtDeath = false;
		for (const auto& [name, call, ends, disables] : rows) {
			SCOPED_TRACE(name);
			rebuild();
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

		void Slider::rebuild() {

			slider = makeSlider();
			::hg::discard = slider->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 100. });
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
