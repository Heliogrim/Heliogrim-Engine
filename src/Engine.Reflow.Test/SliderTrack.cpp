#include "pch.h"

/**/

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
			u32 handle;
			f64 position;
			InputChangePhase phase;
		};

		struct SliderTrack :
			public ReflowModule::SliderFixture<Sent> {
			SharedPtr<uikit::SliderTrack> track;

			[[nodiscard]] sptr<uikit::SliderTrack> sliderTrack() const override {
				return track;
			}

			// With the default width of 112 the travel is 100, so 1 px is 0.01
			void slider(const f32 width_ = 112.F, const f32 padding_ = 0.F) {

				track = makeSliderTrack(
					{
						.track = UikitComponentNames::sliderTrack,
						.bar = UikitComponentNames::sliderBar,
						.fills = { UikitComponentNames::sliderFill },
						.handle = UikitComponentNames::sliderHandle,
						.handleMixed = UikitComponentNames::sliderHandleMixed
					},
					1u
				);
				track->onMove = [this](const u32 handle_, const f64 position_, const InputChangePhase phase_) {
					sent.emplace_back(Sent { handle_, position_, phase_ });
				};

				provider = make_sptr<ThemeProvider>();
				mountThemed(track, sliderTheme(width_, padding_));
			}

			void expect(const u64 index_, const f64 position_, const InputChangePhase phase_) const {
				ASSERT_LT(index_, sent.size());
				EXPECT_EQ(sent[index_].handle, 0u);
				EXPECT_NEAR(sent[index_].position, position_, 1e-9);
				EXPECT_EQ(sent[index_].phase, phase_);
			}
		};
	}

	TEST_F(SliderTrack, PressJumpsAndDragsOn) {
		slider();

		pressAt(xAt(0.5));
		EXPECT_EQ(router.captured(), track);
		// Far below the track, only the capture brings the move and the release here
		const auto outside = static_cast<float>(midY() + 100);
		move(static_cast<float>(xAt(0.5) + 10), outside, ::hg::engine::input::mouse::left);
		mouse(xAt(0.5) + 10, midY() + 100, false, ::hg::engine::input::mouse::left);

		ASSERT_EQ(sent.size(), 3u);
		expect(0u, 0.5, InputChangePhase::eLive);
		expect(1u, 0.6, InputChangePhase::eLive);
		expect(2u, 0.6, InputChangePhase::eCommit);
		EXPECT_TRUE(track->handle(0u)->styleStates() & InteractiveStateFlagBits::eFocus);
	}

	TEST_F(SliderTrack, HandlePressNeedsTheThreshold) {
		slider();
		track->setPosition(0u, 0.5);
		// Laid out, so that the press lands on the handle itself
		tick(window);

		pressAt(xAt(0.5) + 4);
		EXPECT_EQ(router.captured(), track);
		dragAt(xAt(0.5) + 6);
		EXPECT_FALSE(track->isDragging());
		releaseAt(xAt(0.5) + 6);
		EXPECT_TRUE(sent.empty());

		pressAt(xAt(0.5) + 4);
		dragAt(xAt(0.5) + 14);
		EXPECT_TRUE(track->dragged().has_value());
		releaseAt(xAt(0.5) + 14);
		expect(0u, 0.6, InputChangePhase::eLive);

		sent.clear();
		track->setPosition(0u, 0.5);
		mouse(xAt(0.5) + 4, midY() - 12, true, ::hg::engine::input::mouse::left);
		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(track->position(0u), 0.5);
		releaseAt(xAt(0.5) + 4);
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(SliderTrack, StartIsReadAfterTheThreshold) {
		slider();
		track->setPosition(0u, 0.2);

		pressAt(xAt(0.2));
		track->setPosition(0u, 0.5);
		dragAt(xAt(0.2) + 10);
		expect(0u, 0.6, InputChangePhase::eLive);

		track->cancelDrag();
		expect(1u, 0.5, InputChangePhase::eCancel);
		EXPECT_EQ(track->position(0u), 0.5);

		track->setPosition(0u, std::numeric_limits<f64>::quiet_NaN());
		EXPECT_EQ(track->position(0u), 0.);
	}

	TEST_F(SliderTrack, ShiftDoesNotJump) {
		slider();
		track->setPosition(0u, 0.2);

		pressAt(xAt(0.2));
		dragAt(xAt(0.2) + 20);
		dragAt(xAt(0.2) + 20, ::hg::engine::input::mod::shift);
		ASSERT_EQ(sent.size(), 1u);

		dragAt(xAt(0.2) + 30, ::hg::engine::input::mod::shift);
		expect(1u, 0.41, InputChangePhase::eLive);
	}

	TEST_F(SliderTrack, ReleaseOnTheStartCancels) {
		slider();
		track->setPosition(0u, 0.5);

		pressAt(xAt(0.5));
		dragAt(xAt(0.5) + 10);
		dragAt(xAt(0.5));
		releaseAt(xAt(0.5));

		ASSERT_EQ(sent.size(), 3u);
		expect(2u, 0.5, InputChangePhase::eCancel);
	}

	TEST_F(SliderTrack, NoLiveStepSendsNothing) {
		slider();
		track->setPosition(0u, 1.);

		pressAt(xAt(1.));
		dragAt(xAt(1.) + 10);
		releaseAt(xAt(1.) + 10);
		EXPECT_TRUE(sent.empty());

		pressAt(xAt(1.));
		dragAt(xAt(1.) + 10);
		track->cancelDrag();
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(SliderTrack, MoveWithoutButtonCancels) {
		slider();

		pressAt(xAt(0.5));
		move(static_cast<float>(xAt(0.7)), static_cast<float>(midY()));
		ASSERT_EQ(sent.size(), 2u);
		expect(1u, 0., InputChangePhase::eCancel);

		dragAt(xAt(0.9));
		EXPECT_EQ(sent.size(), 2u);
		EXPECT_EQ(track->position(0u), 0.);
	}

	TEST_F(SliderTrack, BlurCancels) {
		slider();

		pressAt(xAt(0.5));
		router.blur(window);

		ASSERT_EQ(sent.size(), 2u);
		expect(1u, 0., InputChangePhase::eCancel);
		EXPECT_FALSE(track->isDragging());
	}

	TEST_F(SliderTrack, DisableCancelsAndTakesNoPress) {
		slider();

		pressAt(xAt(0.5));
		track->setStyleState(InteractiveStateFlagBits::eDisable, true);
		ASSERT_EQ(sent.size(), 2u);
		expect(1u, 0., InputChangePhase::eCancel);
		EXPECT_FALSE(track->handle(0u)->isFocusable());
		releaseAt(xAt(0.5));

		pressAt(xAt(0.5));
		EXPECT_EQ(sent.size(), 2u);
	}

	TEST_F(SliderTrack, DisableSurvivesAHandlerThatDropsTheTrack) {
		slider();
		pressAt(xAt(0.5));

		const auto handle = track->handle(0u);
		const auto dropped = WeakPtr<uikit::SliderTrack> { track };
		const auto raw = track.get();
		track->onMove = [this](const u32, const f64, const InputChangePhase) {
			provider->setChild(make_sptr<ThemeProvider>());
			track.reset();
		};
		raw->setStyleState(InteractiveStateFlagBits::eDisable, true);

		EXPECT_TRUE(dropped.expired());
		EXPECT_TRUE(handle->styleStates() & InteractiveStateFlagBits::eDisable);
	}

	TEST_F(SliderTrack, ALockByTheJumpTakesNoCapture) {

		struct Row {
			const char* name;
			void (*lock)(uikit::SliderTrack&);
		};

		constexpr Row rows[] {
			{
				"disable",
				[](uikit::SliderTrack& track_) { track_.setStyleState(InteractiveStateFlagBits::eDisable, true); }
			}
		};

		for (const auto& [name, lock] : rows) {
			SCOPED_TRACE(name);
			slider();
			track->onMove = [this, lock](const u32, const f64, const InputChangePhase phase_) {
				if (phase_ == InputChangePhase::eLive) {
					lock(*track);
				}
			};

			pressAt(xAt(0.5));

			EXPECT_EQ(router.captured(), nullptr);
			EXPECT_FALSE(track->handle(0u)->styleStates() & InteractiveStateFlagBits::eFocus);
		}
	}

	TEST_F(SliderTrack, PaddingShortensTheTravel) {
		slider(118.F, 3.F);
		EXPECT_EQ(track->travel(), 100.F);

		pressAt(xAt(0.5) + 3);

		expect(0u, 0.5, InputChangePhase::eLive);
	}

	TEST_F(SliderTrack, NoRoomTakesNoPress) {
		slider(12.F);

		pressAt(xAt(0.));
		dragAt(xAt(0.) + 10);

		EXPECT_EQ(track->travel(), 0.F);
		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(track->position(0u), 0.);
	}

	// Room beside the handle, so that a press there would jump and divide by the travel
	TEST_F(SliderTrack, NoTravelTakesNoJump) {
		slider(40.F, 14.F);

		pressAt(static_cast<s32>(track->getLayoutState().layoutOffset.x) + 39);

		EXPECT_EQ(track->travel(), 0.F);
		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(track->position(0u), 0.);
	}

	TEST_F(SliderTrack, FillRunsBetweenCentresAndToTheEnds) {
		slider();

		// The children are the bar, the fills and the handles
		const auto fill = (*track->children())[1];
		const auto left = track->getLayoutState().layoutOffset.x;

		track->setFill(0u, 0., 1.);
		tick(window);
		EXPECT_EQ(fill->getLayoutState().layoutOffset.x, left);
		EXPECT_EQ(fill->getLayoutState().layoutSize.x, 112.F);

		track->setFill(0u, 0.25, 0.5);
		tick(window);
		EXPECT_EQ(fill->getLayoutState().layoutOffset.x, left + 31.F);
		EXPECT_EQ(fill->getLayoutState().layoutSize.x, 25.F);

		track->setPosition(0u, track->position(0u));
		track->setFill(0u, 0.25, 0.5);
		EXPECT_FALSE(track->state().isLayoutPending());

		track->setFill(0u, std::numeric_limits<f64>::quiet_NaN(), 0.5);
		tick(window);
		EXPECT_EQ(fill->getLayoutState().layoutOffset.x, left);
	}

	TEST_F(SliderTrack, OtherMouseButtonsDoNothing) {

		slider();
		constexpr u32 other = 2u;

		mouse(xAt(0.5), midY(), true, other);
		mouse(xAt(0.5), midY(), false, other);
		EXPECT_TRUE(sent.empty());

		pressAt(xAt(0.5));
		sent.clear();
		mouse(xAt(0.5), midY(), false, other);
		EXPECT_TRUE(sent.empty());

		releaseAt(xAt(0.5));
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
	}
}
