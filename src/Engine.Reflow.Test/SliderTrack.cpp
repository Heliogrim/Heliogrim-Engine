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
			void slider(const f32 width_ = 112.F, const f32 padding_ = 0.F, const u32 handles_ = 1u) {

				track = makeSliderTrack(
					{
						.track = UikitComponentNames::sliderTrack,
						.bar = UikitComponentNames::sliderBar,
						.fills = { UikitComponentNames::sliderFill },
						.handle = UikitComponentNames::sliderHandle,
						.handleMixed = UikitComponentNames::sliderHandleMixed
					},
					handles_
				);
				track->onMove = [this](const u32 handle_, const f64 position_, const InputChangePhase phase_) {
					sent.emplace_back(Sent { handle_, position_, phase_ });
				};

				provider = make_sptr<ThemeProvider>();
				mountThemed(track, sliderTheme(width_, padding_));
			}

			// Focus by a press on the handle at 0, which sends nothing
			void focusHandle() {
				pressAt(xAt(0.));
				releaseAt(xAt(0.));
			}

			// The handle a drag of 10 px from x_ moves
			[[nodiscard]] Opt<u32> picked(const s32 x_) {
				pressAt(x_);
				dragAt(x_ + 10);
				const auto index = track->dragged();
				track->cancelDrag();
				releaseAt(x_ + 10);
				return index;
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

	TEST_F(SliderTrack, DisableByTheCancelOfALostReleaseTakesNoPress) {
		slider();
		pressAt(xAt(0.5));
		track->onMove = [this](const u32, const f64, const InputChangePhase phase_) {
			if (phase_ == InputChangePhase::eCancel) {
				track->setStyleState(InteractiveStateFlagBits::eDisable, true);

			} else {
				ADD_FAILURE() << "a new drag";
			}
		};

		pressAt(xAt(0.8));

		EXPECT_EQ(track->dragged(), None);
		EXPECT_EQ(track->position(0u), 0.);
	}

	TEST_F(SliderTrack, ALostReleaseWhoseCancelRemovesTheTrackTakesNoPress) {
		slider();
		pressAt(xAt(0.5));
		sent.clear();
		const auto outside = xAt(0.8);
		const auto at = midY();
		track->onMove = [this](const u32 handle_, const f64 position_, const InputChangePhase phase_) {
			sent.emplace_back(Sent { handle_, position_, phase_ });
			if (phase_ == InputChangePhase::eCancel) {
				provider->setChild(make_sptr<ThemeProvider>());
			}
		};

		// The test still holds the removed track
		::hg::discard = mouse(outside, at, true, ::hg::engine::input::mouse::left);

		ASSERT_EQ(sent.size(), 1u);
		expect(0u, 0., InputChangePhase::eCancel);
		EXPECT_FALSE(track->isDragging());
	}

	TEST_F(SliderTrack, DisableSurvivesAHandlerThatDropsTheTrack) {
		slider();
		pressAt(xAt(0.5));

		const auto handle = track->handle(0u);
		const auto dropped = WeakPtr<uikit::SliderTrack> { track };
		const auto raw = track.get();
		track->onMove = [this, handle](const u32, const f64, const InputChangePhase) {
			EXPECT_TRUE(handle->styleStates() & InteractiveStateFlagBits::eDisable);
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
			},
			{
				"locked",
				[](uikit::SliderTrack& track_) { track_.setLocked(true); }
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

	TEST_F(SliderTrack, ADisabledTrackFadesItsBarAndFills) {
		slider();
		auto theme = sliderTheme(112.F, 0.F);
		auto faded = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eDisable } };
		faded.paint.with<attr::PaintStyle::tint>(engine::color { 255.F, 255.F, 255.F, 102.F });
		for (const auto name : { UikitComponentNames::sliderBar, UikitComponentNames::sliderFill }) {
			auto style = theming::ComponentStyle {};
			style.paint.with<attr::PaintStyle::tint>(engine::color { 255.F, 255.F, 255.F, 255.F });
			style.states.emplace_back(faded);
			theme.addComponentStyle(name, ::hg::move(style));
		}
		useTheme(::hg::move(theme));
		provider->cascadeContextChange(false);
		track->setFill(0u, 0., 1.);
		tick(window);

		const auto strongest = [this](const size_t index_) {
			auto buffer = ReflowCommandBuffer {};
			(*track->children())[index_]->render(&buffer);
			auto alpha = 0u;
			for (const auto& vertex : buffer._alpha.vertices) {
				alpha = std::max<u32>(alpha, vertex.color.w);
			}
			for (const auto& vertex : buffer._opaque.vertices) {
				alpha = std::max<u32>(alpha, vertex.color.w);
			}
			return alpha;
		};

		EXPECT_EQ(strongest(0u), 255u);
		EXPECT_EQ(strongest(1u), 255u);

		track->setStyleState(InteractiveStateFlagBits::eDisable, true);
		tick(window);
		EXPECT_NEAR(strongest(0u), 102u, 1u);
		EXPECT_NEAR(strongest(1u), 102u, 1u);

		track->setStyleState(InteractiveStateFlagBits::eDisable, false);
		tick(window);
		EXPECT_EQ(strongest(0u), 255u);
		EXPECT_EQ(strongest(1u), 255u);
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

	TEST_F(SliderTrack, KeysReportSteps) {
		slider(112.F, 0.F, 2u);
		track->setPosition(1u, 1.);
		tick(window);
		focusHandle();

		auto steps = Vector<f64> {};
		auto edges = Vector<bool> {};
		track->onStep = [&steps](const u32, const f64 steps_) {
			steps.emplace_back(steps_);
		};
		track->onEdge = [&edges](const u32, const bool upper_) {
			edges.emplace_back(upper_);
		};

		struct Row {
			u32 key;
			u16 modifier;
			f64 steps;
		};
		namespace key_code = ::hg::engine::input::key;
		namespace mod = ::hg::engine::input::mod;
		constexpr auto rows = std::array {
			Row { key_code::right, 0u, 1. },
			Row { key_code::left, 0u, -1. },
			Row { key_code::up, mod::shift, 0.1 },
			Row { key_code::down, mod::ctrl, -10. },
			Row { key_code::pageUp, 0u, 10. },
			Row { key_code::pageUp, mod::ctrl, 10. },
			Row { key_code::pageDown, mod::shift, -10. }
		};

		for (const auto& row : rows) {
			steps.clear();
			key(row.key, row.modifier);
			ASSERT_EQ(steps.size(), 1u) << row.key;
			EXPECT_EQ(steps[0u], row.steps) << row.key;
		}

		steps.clear();
		key(key_code::home);
		key(key_code::end);
		EXPECT_EQ(edges, (Vector<bool> { false, true }));

		EXPECT_EQ(key(key_code::a).response, EventResponse::eUnhandled);
		// Tab passes through to the next handle
		key(key_code::tab);
		EXPECT_TRUE(track->handle(1u)->styleStates() & InteractiveStateFlagBits::eFocus);
		EXPECT_TRUE(steps.empty());
	}

	TEST_F(SliderTrack, EscapePutsTheStartBack) {
		slider();
		focusHandle();

		auto steps = 0u;
		track->onStep = [&steps](const u32, const f64) {
			++steps;
		};

		// Escape before the threshold ends the gesture without an event
		pressAt(xAt(0.));
		key(::hg::engine::input::key::escape);
		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(router.captured(), nullptr);

		// Before the threshold
		pressAt(xAt(0.));
		key(::hg::engine::input::key::right);
		EXPECT_EQ(steps, 0u);
		releaseAt(xAt(0.));

		pressAt(xAt(0.5));
		key(::hg::engine::input::key::right);
		EXPECT_EQ(steps, 0u);

		key(::hg::engine::input::key::escape);
		ASSERT_EQ(sent.size(), 2u);
		expect(1u, 0., InputChangePhase::eCancel);
		EXPECT_EQ(track->position(0u), 0.);
		EXPECT_EQ(router.captured(), nullptr);

		key(::hg::engine::input::key::right);
		EXPECT_EQ(steps, 1u);
	}

	TEST_F(SliderTrack, BoundsStopTheDrag) {
		slider();
		track->setPosition(0u, 0.5);
		track->setBounds(0u, 0., 0.6);
		tick(window);

		pressAt(xAt(0.5));
		dragAt(xAt(0.5) + 30);
		releaseAt(xAt(0.5) + 30);
		expect(0u, 0.6, InputChangePhase::eLive);
		expect(1u, 0.6, InputChangePhase::eCommit);

		// The jump stops there too, a position set by code does not
		sent.clear();
		track->setPosition(0u, 0.2);
		tick(window);
		pressAt(xAt(0.9));
		expect(0u, 0.6, InputChangePhase::eLive);
		releaseAt(xAt(0.9));

		// A jump beyond the bound leaves the handle there until the pointer is back
		sent.clear();
		track->setPosition(0u, 0.2);
		tick(window);
		pressAt(xAt(0.8));
		expect(0u, 0.6, InputChangePhase::eLive);
		dragAt(xAt(0.7));
		EXPECT_EQ(sent.size(), 1u);
		dragAt(xAt(0.5));
		expect(1u, 0.5, InputChangePhase::eLive);
		releaseAt(xAt(0.5));

		track->setPosition(0u, 0.8);
		EXPECT_EQ(track->position(0u), 0.8);
	}

	TEST_F(SliderTrack, EqualHandlesArePickedByTheSide) {
		slider(112.F, 0.F, 2u);
		track->setPosition(0u, 0.5);
		track->setPosition(1u, 0.5);
		tick(window);
		const auto centre = xAt(0.5);

		EXPECT_EQ(picked(centre - 4).value(), 0u);
		track->setPosition(0u, 0.5);
		EXPECT_EQ(picked(centre + 4).value(), 1u);
		track->setPosition(1u, 0.5);
		EXPECT_EQ(picked(centre).value(), 1u);
		track->setPosition(1u, 0.5);

		// No room upwards for the high one
		track->setBounds(1u, 0., 0.5);
		EXPECT_EQ(picked(centre).value(), 0u);
		EXPECT_EQ(picked(centre + 4).value(), 0u);

		// No room downwards for the low one
		track->setBounds(0u, 0.5, 1.);
		track->setBounds(1u, 0., 1.);
		EXPECT_EQ(picked(centre - 4).value(), 1u);

		// Positions that differ by rounding only share a centre
		track->setBounds(0u, 0., 1.);
		track->setPosition(0u, 0.3);
		track->setPosition(1u, 0.1 + 0.1 + 0.1);
		tick(window);
		EXPECT_EQ(picked(xAt(0.3) + 4).value(), 1u);
	}

	TEST_F(SliderTrack, HeldBeforeItMoves) {
		slider();
		EXPECT_FALSE(track->isHeld());

		pressAt(xAt(0.));
		EXPECT_TRUE(track->isHeld());
		EXPECT_FALSE(track->isDragging());

		releaseAt(xAt(0.));
		EXPECT_FALSE(track->isHeld());
		EXPECT_FALSE(track->isDragging());

		pressAt(xAt(0.));
		track->cancelDrag();
		EXPECT_FALSE(track->isHeld());
		releaseAt(xAt(0.));

		pressAt(xAt(0.));
		router.blur(window);
		EXPECT_FALSE(track->isHeld());
	}

	TEST_F(SliderTrack, MixedSwapsTheHandleStyle) {
		slider();
		const auto handle = track->handle(0u);

		track->setMixed(0u, true);
		EXPECT_EQ(handle->component, UikitComponentNames::sliderHandleMixed);

		track->setMixed(0u, false);
		EXPECT_EQ(handle->component, UikitComponentNames::sliderHandle);
	}

	TEST_F(SliderTrack, LockEndsTheDrag) {
		slider();

		pressAt(xAt(0.5));
		track->setLocked(true);
		ASSERT_EQ(sent.size(), 2u);
		expect(1u, 0., InputChangePhase::eCancel);
		releaseAt(xAt(0.5));

		// As on a disabled input, the focus stays and the keys do nothing
		EXPECT_TRUE(track->handle(0u)->styleStates() & InteractiveStateFlagBits::eFocus);
		pressAt(xAt(0.5));
		releaseAt(xAt(0.5));
		EXPECT_EQ(sent.size(), 2u);

		auto steps = 0u;
		track->onStep = [&steps](const u32, const f64) {
			++steps;
		};
		key(::hg::engine::input::key::right);
		EXPECT_EQ(steps, 0u);

		router.blur(window);
		key(::hg::engine::input::key::tab);
		EXPECT_FALSE(track->handle(0u)->styleStates() & InteractiveStateFlagBits::eFocus);

		track->setLocked(false);
		key(::hg::engine::input::key::tab);
		EXPECT_TRUE(track->handle(0u)->styleStates() & InteractiveStateFlagBits::eFocus);
	}

	TEST_F(SliderTrack, DropInsideAHandlerIsSafe) {
		auto dropped = WeakPtr<uikit::SliderTrack> {};
		const auto drop = [this, &dropped] {
			dropped = track;
			provider->setChild(make_sptr<ThemeProvider>());
			track.reset();
			// The handle and the router hold the track while it handles the key
			EXPECT_FALSE(dropped.expired());
		};

		slider();
		focusHandle();
		track->onStep = [drop](const u32, const f64) {
			drop();
		};
		key(::hg::engine::input::key::right);
		EXPECT_EQ(track, nullptr);
		EXPECT_TRUE(dropped.expired());

		slider();
		focusHandle();
		track->onEdge = [drop](const u32, const bool) {
			drop();
		};
		key(::hg::engine::input::key::end);
		EXPECT_EQ(track, nullptr);
		EXPECT_TRUE(dropped.expired());

		// Last, the press leaves its capture behind
		slider();
		track->onMove = [drop](const u32, const f64, const InputChangePhase) {
			drop();
		};
		pressAt(xAt(0.5));
		EXPECT_EQ(track, nullptr);
		EXPECT_TRUE(dropped.expired());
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
