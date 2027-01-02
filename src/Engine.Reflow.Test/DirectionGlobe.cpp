#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>

#include "SliderFixture.hpp"
#include "WidgetTestKit.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		namespace key_code = ::hg::engine::input::key;
		namespace mod = ::hg::engine::input::mod;

		constexpr auto left = ::hg::engine::input::mouse::left;
		constexpr auto needleColor = engine::color { 30.F, 0.F, 0.F, 255.F };
		constexpr auto dotColor = engine::color { 50.F, 0.F, 0.F, 255.F };
		constexpr auto faceColor = engine::color { 5.F, 0.F, 0.F, 255.F };
		constexpr auto faceFocusColor = engine::color { 60.F, 0.F, 0.F, 255.F };
		constexpr auto faceDisabledColor = engine::color { 70.F, 0.F, 0.F, 255.F };
		// The middle of the globe; a press moves nothing wherever it is
		constexpr auto middle = 32;

		[[nodiscard]] theming::ComponentStyle filled(const f32 side_, ref<const engine::color> color_) {
			auto style = sized(side_, side_);
			style.paint.with<attr::PaintStyle::tint>(color_);
			style.paint.with<attr::PaintStyle::borderRadius>(math::fvec4 { side_ * 0.5F });
			style.paint.with<attr::PaintStyle::borderColor>(color_);
			return style;
		}

		struct Sent {
			math::dvec2 value;
			InputChangePhase phase;
		};

		// A globe of 64 with a face of 56, so one px is 90 / 28 degrees
		struct DirectionGlobe :
			public ReflowModule::SliderFixture<Sent> {
			sptr<uikit::DirectionGlobe> globe;

			void SetUp() override {
				RouterFixture::SetUp();
				remount();
			}

			[[nodiscard]] sptr<SliderTrack> sliderTrack() const override {
				return nullptr;
			}

			// A new globe under a new theme provider
			void remount() {
				if (globe != nullptr) {
					router.blur(window);
				}
				provider = make_sptr<uikit::ThemeProvider>();

				auto theme = theming::Theme {};
				theme.addComponentStyle(UikitComponentNames::directionGlobe, sized(64.F, 64.F));
				auto face = filled(56.F, faceColor);
				for (const auto& [state, color] : {
					std::pair { InteractiveStateFlagBits::eFocus, faceFocusColor },
					std::pair { InteractiveStateFlagBits::eDisable, faceDisabledColor }
				}) {
					auto layer = theming::StateLayer { .mask = StyleStates { state } };
					layer.paint.with<attr::PaintStyle::tint>(color);
					face.states.emplace_back(::hg::move(layer));
				}
				theme.addComponentStyle(UikitComponentNames::directionGlobeFace, ::hg::move(face));

				auto needle = theming::ComponentStyle {};
				needle.paint.with<attr::PaintStyle::borderColor>(needleColor);
				needle.paint.with<attr::PaintStyle::borderWidth>(2.F);
				theme.addComponentStyle(UikitComponentNames::directionGlobeNeedle, theming::ComponentStyle { needle });
				theme.addComponentStyle(UikitComponentNames::directionGlobeNeedleBack, ::hg::move(needle));

				theme.addComponentStyle(UikitComponentNames::directionGlobeDot, filled(8.F, dotColor));
				theme.addComponentStyle(UikitComponentNames::directionGlobeDotBack, filled(8.F, dotColor));

				globe = makeDirectionGlobe();
				::hg::discard = globe->onInputChange([this](ref<const InputChangeEvent> event_) {
					sent.emplace_back(Sent { globe != nullptr ? globe->value() : math::dvec2 {}, event_.phase });
					return EventResponse::eUnhandled;
				});
				mountThemed(globe, ::hg::move(theme));
				sent.clear();
			}

			void put(const f64 azimuth_, const f64 elevation_) {
				globe->setValue({ azimuth_, elevation_ });
				tick(window);
			}

			void press(const s32 x_ = middle, const s32 y_ = middle) {
				::hg::discard = mouse(x_, y_, true, left);
			}

			void release(const s32 x_ = middle, const s32 y_ = middle) {
				::hg::discard = mouse(x_, y_, false, left);
			}

			// By this much from the middle, where press() is
			void drag(const s32 dx_, const s32 dy_, const u16 modifier_ = 0u) {
				::hg::discard = move(
					static_cast<float>(middle + dx_),
					static_cast<float>(middle + dy_),
					left,
					modifier_
				);
				tick(window);
			}

			void expectValue(const f64 azimuth_, const f64 elevation_) const {
				EXPECT_NEAR(globe->value().x, azimuth_, 1e-3);
				EXPECT_NEAR(globe->value().y, elevation_, 1e-3);
			}

			void expectCancelled(const math::dvec2 start_) const {
				ASSERT_FALSE(sent.empty());
				EXPECT_EQ(sent.back().phase, InputChangePhase::eCancel);
				EXPECT_EQ(sent.back().value, start_);
				EXPECT_EQ(globe->value(), start_);
				EXPECT_EQ(count(InputChangePhase::eCancel), 1);
				EXPECT_FALSE(globe->isHeld());
			}

			[[nodiscard]] bool focused() const {
				return static_cast<bool>(globe->styleStates() & InteractiveStateFlagBits::eFocus);
			}

			[[nodiscard]] std::vector<math::vec2> vertices(ref<const engine::color> color_) const {
				auto buffer = ReflowCommandBuffer {};
				globe->dial()->render(&buffer);
				auto result = std::vector<math::vec2> {};
				for (const auto& v : buffer._opaque.vertices) {
					if (v.color.x == static_cast<u8>(color_.r) && v.color.y == 0u && v.color.z == 0u) {
						result.emplace_back(v.position);
					}
				}
				return result;
			}

			[[nodiscard]] f32 dotX() const {
				const auto points = vertices(dotColor);
				EXPECT_FALSE(points.empty());
				if (points.empty()) {
					return 0.F;
				}

				const auto [low, high] = std::ranges::minmax(points, {}, &math::vec2::x);
				return (low.x + high.x) * 0.5F;
			}
		};
	}

	TEST_F(DirectionGlobe, DragStartsTowardsThePointer) {
		ASSERT_EQ(globe->dial()->radius(), 28.F);

		struct Case {
			math::dvec2 start;
			f64 azimuth;
		};

		for (const auto& [start, azimuth] : {
			Case { { 0., 75.1 }, 22.5 },
			Case { { 180., -80. }, 157.5 },
			Case { { 142., 38. }, 119.5 }
		}) {
			SCOPED_TRACE(start.x);
			put(start.x, start.y);
			const auto before = dotX();

			press();
			drag(7, 0);
			expectValue(azimuth, start.y);
			EXPECT_GT(dotX(), before);
			release(middle + 7);
		}
	}

	TEST_F(DirectionGlobe, UpRaisesTheSun) {
		put(142., 38.);
		press();
		drag(0, -14);
		expectValue(142., 83.);
	}

	TEST_F(DirectionGlobe, PressMovesNothing) {
		put(142., 38.);
		ASSERT_FALSE(focused());

		press(2, 2);
		EXPECT_TRUE(globe->isHeld());
		EXPECT_EQ(router.captured(), globe);
		release(2, 2);

		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(globe->value(), (math::dvec2 { 142., 38. }));
		EXPECT_TRUE(focused());
	}

	TEST_F(DirectionGlobe, AzimuthWraps) {
		put(350., 10.);
		press();
		drag(7, 0);
		expectValue(12.5, 10.);
		EXPECT_NEAR(globe->gestureDelta().x, 22.5, 1e-3);

		release(middle + 7);
		ASSERT_EQ(sent.size(), 2u);
		EXPECT_EQ(sent.back().phase, InputChangePhase::eCommit);
		EXPECT_EQ(globe->gestureDelta(), (math::dvec2 { 0., 0. }));
	}

	TEST_F(DirectionGlobe, FullTurnIsNoChange) {
		press();
		drag(56, 0);
		drag(112, 0);
		release(middle + 112);
		expectCancelled({ 0., 0. });

		sent.clear();
		press();
		drag(168, 0);
		release(middle + 168);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_EQ(count(InputChangePhase::eCancel), 0);
		expectValue(180., 0.);
	}

	TEST_F(DirectionGlobe, ElevationStops) {
		put(142., 38.);
		press();
		drag(0, -100);
		EXPECT_EQ(globe->value().y, 90.);
		EXPECT_EQ(globe->value().x, 142.);
	}

	TEST_F(DirectionGlobe, ModifiersScaleWithoutAJump) {
		press();
		drag(14, 0);
		expectValue(45., 0.);
		drag(14, 0, mod::shift);
		expectValue(45., 0.);
		drag(28, 0, mod::shift);
		expectValue(49.5, 0.);
		release(middle + 28);

		remount();
		press();
		drag(14, 0, mod::ctrl);
		expectValue(90., 0.);
		drag(14, 0);
		expectValue(90., 0.);
	}

	TEST_F(DirectionGlobe, EscRestores) {
		put(123.456789, 12.3);
		press();
		drag(7, -7);
		ASSERT_EQ(count(InputChangePhase::eLive), 1);

		::hg::discard = key(key_code::escape);
		expectCancelled({ 123.456789, 12.3 });
		EXPECT_EQ(router.captured(), nullptr);

		drag(20, 0);
		EXPECT_EQ(sent.size(), 2u);
		EXPECT_EQ(globe->value(), (math::dvec2 { 123.456789, 12.3 }));
	}

	TEST_F(DirectionGlobe, MoveWithoutButtonCancels) {
		put(360., 0.);
		press();
		drag(7, 0);
		::hg::discard = move(static_cast<float>(middle + 9), static_cast<float>(middle), 0u);
		expectCancelled({ 360., 0. });
	}

	TEST_F(DirectionGlobe, BlurCancels) {
		put(142., 38.);
		press();
		drag(7, 0);
		router.blur(window);
		expectCancelled({ 142., 38. });
	}

	TEST_F(DirectionGlobe, DisableCancels) {
		struct Case {
			const char* name;
			std::function<void(uikit::DirectionGlobe&)> end;
			math::dvec2 after;
		};

		for (const auto& [name, end, after] : {
			Case { "disable", [](uikit::DirectionGlobe& globe_) { globe_.disable(); }, { 142., 38. } },
			Case { "read-only", [](uikit::DirectionGlobe& globe_) { globe_.setReadOnly(true); }, { 142., 38. } },
			Case {
				"missing",
				[](uikit::DirectionGlobe& globe_) { globe_.onBindingMissing(attr::InputData::value, true); },
				{ 142., 38. }
			},
			Case {
				"disabled state",
				[](uikit::DirectionGlobe& globe_) { globe_.setStyleState(InteractiveStateFlagBits::eDisable, true); },
				{ 142., 38. }
			},
			Case { "settle", [](uikit::DirectionGlobe& globe_) { globe_.settleEdit(); }, { 142., 38. } },
			Case { "new value", [](uikit::DirectionGlobe& globe_) { globe_.setValue({ 10., 20. }); }, { 10., 20. } }
		}) {
			SCOPED_TRACE(name);
			remount();
			put(142., 38.);
			press();
			drag(7, 0);

			end(*globe);
			ASSERT_EQ(sent.size(), 2u);
			EXPECT_EQ(sent.back().phase, InputChangePhase::eCancel);
			EXPECT_EQ(sent.back().value, (math::dvec2 { 142., 38. }));
			EXPECT_EQ(globe->value(), after);
			EXPECT_FALSE(globe->isHeld());
			release(middle + 7);
			EXPECT_EQ(sent.size(), 2u);
		}
	}

	TEST_F(DirectionGlobe, KeysMoveBothAngles) {
		struct Case {
			math::dvec2 start;
			u32 key;
			u16 modifier;
			math::dvec2 after;
		};

		for (const auto& [start, code, modifier, after] : {
			Case { { 100., 10. }, key_code::right, 0u, { 101., 10. } },
			Case { { 100., 10. }, key_code::left, 0u, { 99., 10. } },
			Case { { 100., 10. }, key_code::up, 0u, { 100., 11. } },
			Case { { 100., 10. }, key_code::down, 0u, { 100., 9. } },
			Case { { 100., 10. }, key_code::right, mod::shift, { 100.1, 10. } },
			Case { { 100., 10. }, key_code::up, mod::ctrl, { 100., 20. } },
			Case { { 100., 15. }, key_code::pageUp, 0u, { 100., 25. } },
			Case { { 100., 15. }, key_code::pageDown, 0u, { 100., 5. } },
			Case { { 100., 10. }, key_code::home, 0u, { 100., -90. } },
			Case { { 100., 10. }, key_code::end, 0u, { 100., 90. } },
			Case { { 359.5, 0. }, key_code::right, 0u, { 0.5, 0. } },
			Case { { 0., 0. }, key_code::left, 0u, { 359., 0. } }
		}) {
			SCOPED_TRACE(std::format("key {} from {} {}", code, start.x, start.y));
			remount();
			put(start.x, start.y);
			press();
			release();

			::hg::discard = key(code, modifier);
			expectValue(after.x, after.y);
			ASSERT_EQ(sent.size(), 1u);
			EXPECT_EQ(sent.back().phase, InputChangePhase::eCommit);
		}

		put(100., 90.);
		sent.clear();
		EXPECT_TRUE(key(key_code::up).isConsumed());
		::hg::discard = key(key_code::end);
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(DirectionGlobe, LockTakesNoFocus) {
		press();
		release();
		ASSERT_TRUE(focused());

		for (const auto readOnly : { false, true }) {
			SCOPED_TRACE(readOnly);
			router.blur(window);
			remount();
			if (readOnly) {
				globe->setReadOnly(true);

			} else {
				globe->disable();
			}

			EXPECT_FALSE(globe->isFocusable());
			press();
			EXPECT_FALSE(focused());
			EXPECT_FALSE(globe->isHeld());
			drag(7, 0);
			release();
			::hg::discard = globe->invokeOnKeyDown(KeyboardEvent { key_code::right, true, 0u });
			EXPECT_TRUE(sent.empty());
		}
	}

	TEST_F(DirectionGlobe, BoundValueWaitsForTheDrag) {
		press();
		globe->follow({ 10., 10. });
		EXPECT_EQ(globe->value(), (math::dvec2 { 10., 10. }));
		EXPECT_TRUE(globe->isHeld());

		drag(7, 0);
		expectValue(32.5, 10.);
		EXPECT_TRUE(globe->isEditing());
		globe->follow({ 200., 0. });
		expectValue(32.5, 10.);
		EXPECT_EQ(sent.size(), 1uz);
	}

	TEST_F(DirectionGlobe, MixedEndsWithTheFirstStep) {
		globe->setMixed(true);
		press();
		release();
		EXPECT_TRUE(globe->isMixed());

		press();
		drag(7, 0);
		EXPECT_FALSE(globe->isMixed());
		::hg::discard = key(key_code::escape);
		EXPECT_TRUE(globe->isMixed());

		::hg::discard = key(key_code::right);
		EXPECT_FALSE(globe->isMixed());
	}

	TEST_F(DirectionGlobe, DropInsideAHandlerIsSafe) {
		for (const auto phase : { InputChangePhase::eLive, InputChangePhase::eCommit, InputChangePhase::eCancel }) {
			SCOPED_TRACE(static_cast<s32>(phase));
			remount();

			auto dropped = wptr<uikit::DirectionGlobe> {};
			auto seen = false;
			::hg::discard = globe->onInputChange([this, phase, &dropped, &seen](ref<const InputChangeEvent> event_) {
				if (event_.phase != phase || seen) {
					return EventResponse::eConsumed;
				}

				seen = true;
				dropped = globe;
				provider->setChild(make_sptr<uikit::ThemeProvider>());
				globe.reset();
				EXPECT_FALSE(dropped.expired());
				return EventResponse::eConsumed;
			});

			// Without the router, which would hold the globe
			const auto raw = globe.get();
			const auto down = MouseEvent { math::ivec2 { middle, middle }, left, true, 0u };
			::hg::discard = raw->invokeOnMouseButtonDown(down);
			::hg::discard = raw->invokeOnMouseMove(
				MouseMoveEvent {
					math::fvec2 { static_cast<f32>(middle + 7), static_cast<f32>(middle) },
					math::fvec2 { 0.F },
					left,
					0u
				}
			);
			if (phase == InputChangePhase::eCommit) {
				::hg::discard = raw->invokeOnMouseButtonUp(
					MouseEvent { math::ivec2 { middle + 7, middle }, left, false, 0u }
				);

			} else if (phase == InputChangePhase::eCancel) {
				::hg::discard = raw->invokeOnKeyDown(KeyboardEvent { key_code::escape, true, 0u });
			}

			EXPECT_TRUE(seen);
			EXPECT_EQ(globe, nullptr);
			EXPECT_TRUE(dropped.expired());
		}

		for (const auto& end : std::initializer_list<std::function<void(uikit::DirectionGlobe&)>> {
			[](uikit::DirectionGlobe& globe_) { globe_.disable(); },
			[](uikit::DirectionGlobe& globe_) { globe_.setReadOnly(true); },
			[](uikit::DirectionGlobe& globe_) { ::hg::discard = globe_.invokeOnBlur(FocusEvent { sptr<Widget> {} }); },
			[](uikit::DirectionGlobe& globe_) { globe_.setValue({ 10., 20. }); }
		}) {
			remount();
			const auto held = wptr<uikit::DirectionGlobe> { globe };
			const auto raw = globe.get();
			::hg::discard = raw->invokeOnMouseButtonDown(MouseEvent { math::ivec2 { middle, middle }, left, true, 0u });
			::hg::discard = raw->invokeOnMouseMove(
				MouseMoveEvent {
					math::fvec2 { static_cast<f32>(middle + 7), static_cast<f32>(middle) },
					math::fvec2 { 0.F },
					left,
					0u
				}
			);
			::hg::discard = raw->onInputChange([this](ref<const InputChangeEvent>) {
				provider->setChild(make_sptr<uikit::ThemeProvider>());
				globe.reset();
				return EventResponse::eConsumed;
			});

			end(*raw);
			EXPECT_EQ(globe, nullptr);
			EXPECT_TRUE(held.expired());
		}

		// A key commits on its own
		remount();
		auto dropped = wptr<uikit::DirectionGlobe> { globe };
		::hg::discard = globe->onInputChange([this](ref<const InputChangeEvent>) {
			provider->setChild(make_sptr<uikit::ThemeProvider>());
			globe.reset();
			return EventResponse::eConsumed;
		});
		::hg::discard = globe.get()->invokeOnKeyDown(KeyboardEvent { key_code::right, true, 0u });
		EXPECT_TRUE(dropped.expired());
	}

	TEST_F(DirectionGlobe, MissingValueHasNoNeedle) {
		put(142., 38.);
		ASSERT_FALSE(vertices(needleColor).empty());
		ASSERT_FALSE(vertices(dotColor).empty());

		for (const auto missing : { true, false }) {
			globe->onBindingMissing(attr::InputData::value, missing);
			tick(window);
			EXPECT_EQ(vertices(needleColor).empty(), missing);
			EXPECT_EQ(vertices(dotColor).empty(), missing);
		}

		put(std::numeric_limits<f64>::quiet_NaN(), 0.);
		EXPECT_TRUE(vertices(needleColor).empty());
		EXPECT_TRUE(vertices(dotColor).empty());

		press();
		drag(7, 0);
		release(middle + 7);
		::hg::discard = key(key_code::up);
		EXPECT_TRUE(sent.empty());

	}

	TEST_F(DirectionGlobe, MissingValueHoldsThePressUntilAValueArrives) {
		for (const auto atPress : { true, false }) {
			SCOPED_TRACE(atPress);
			remount();
			put(atPress ? std::numeric_limits<f64>::quiet_NaN() : 142., 0.);
			press();
			globe->follow({ std::numeric_limits<f64>::quiet_NaN(), 0. });

			drag(7, 0);
			EXPECT_TRUE(sent.empty());

			globe->follow({ 10., 10. });
			EXPECT_EQ(globe->value(), (math::dvec2 { 10., 10. }));

			drag(14, 0);
			expectValue(55., 10.);
			ASSERT_EQ(sent.size(), 1uz);
		}
	}

	TEST_F(DirectionGlobe, SideIsTakenAtTheFirstStep) {
		press();
		globe->follow({ 180., 0. });
		tick(window);
		const auto before = dotX();

		drag(7, 0);
		expectValue(157.5, 0.);
		EXPECT_GT(dotX(), before);

		// And stays, although the sun is back in the north
		drag(42, 0);
		expectValue(45., 0.);
	}

	TEST_F(DirectionGlobe, CancelDragEndsOnlyALiveDrag) {
		put(142., 38.);
		const auto start = globe->value();

		EXPECT_FALSE(globe->isDragging());
		globe->cancelDrag();
		EXPECT_TRUE(sent.empty());

		press();
		drag(14, 0);
		EXPECT_TRUE(globe->isDragging());

		globe->cancelDrag();
		EXPECT_FALSE(globe->isDragging());
		expectCancelled(start);

		const auto amount = sent.size();
		globe->cancelDrag();
		EXPECT_EQ(sent.size(), amount);
	}

	TEST_F(DirectionGlobe, ArrowKeyLeavesADragAlone) {
		press();
		drag(14, 0);
		const auto dragged = globe->value();
		const auto amount = sent.size();

		EXPECT_TRUE(key(key_code::up).isConsumed());
		EXPECT_EQ(globe->value(), dragged);
		EXPECT_EQ(sent.size(), amount);
		EXPECT_TRUE(globe->isDragging());

		release(middle + 14);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);

		// The same key moves the globe once the button is up
		::hg::discard = key(key_code::up);
		EXPECT_NE(globe->value(), dragged);
	}

	TEST_F(DirectionGlobe, OtherButtonsNeitherStartNorEndADrag) {
		constexpr auto other = left + 2u;

		::hg::discard = mouse(middle, middle, true, other);
		drag(14, 0);
		EXPECT_FALSE(globe->isHeld());
		EXPECT_TRUE(sent.empty());
		::hg::discard = mouse(middle + 14, middle, false, other);

		press();
		drag(14, 0);
		::hg::discard = mouse(middle + 14, middle, false, other);
		EXPECT_TRUE(globe->isDragging());
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);

		release(middle + 14);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
	}

	TEST_F(DirectionGlobe, DragWhichOnlyRaisesIsACommit) {
		put(142., 38.);

		press();
		drag(0, -14);
		release(middle, middle - 14);

		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_EQ(count(InputChangePhase::eCancel), 0);
		EXPECT_EQ(globe->value().x, 142.);
		EXPECT_NEAR(globe->value().y, 83., 1e-3);
	}

	TEST_F(DirectionGlobe, SecondPressCancelsADragWhoseReleaseWasLost) {
		put(142., 38.);
		press();
		drag(7, 0);

		press();
		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
		EXPECT_EQ(sent.back().value, (math::dvec2 { 142., 38. }));
		EXPECT_TRUE(globe->isHeld());

		// The new press drags on its own
		sent.clear();
		drag(7, 0);
		release(middle + 7);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
	}

	TEST_F(DirectionGlobe, HandlerMayDisableOrSetAValue) {
		for (const auto phase : { InputChangePhase::eLive, InputChangePhase::eCommit }) {
			for (const auto disables : { true, false }) {
				SCOPED_TRACE(static_cast<s32>(phase));
				SCOPED_TRACE(disables);
				remount();
				::hg::discard = globe->onInputChange([this, phase, disables](ref<const InputChangeEvent> event_) {
					if (event_.phase == phase) {
						if (disables) {
							globe->disable();

						} else {
							globe->setValue({ 10., 20. });
						}
					}
					return EventResponse::eUnhandled;
				});

				press();
				drag(7, 0);
				release(middle + 7);

				// In eLive the drag is cancelled, in eCommit it is over
				ASSERT_EQ(sent.size(), 2u);
				EXPECT_EQ(sent.back().phase, phase == InputChangePhase::eLive ?
					InputChangePhase::eCancel :
					InputChangePhase::eCommit);
				EXPECT_FALSE(globe->isHeld());

				const auto kept = phase == InputChangePhase::eLive ? 0. : 22.5;
				expectValue(disables ? kept : 10., disables ? 0. : 20.);
			}
		}
	}

	TEST_F(DirectionGlobe, SurfacesFollowTheStatesOfTheGlobe) {
		// Off the view axis, so the needle has a length to draw
		put(142., 38.);
		ASSERT_FALSE(vertices(faceColor).empty());

		press();
		release();
		tick(window);
		EXPECT_FALSE(vertices(faceFocusColor).empty());

		globe->disable();
		tick(window);
		EXPECT_FALSE(vertices(faceDisabledColor).empty());

		// The dial outlives the globe, its surfaces must not keep the pointer to it
		const auto dial = globe->dial();
		const auto dropped = wptr<uikit::DirectionGlobe> { globe };
		router.blur(window);
		provider->setChild(make_sptr<uikit::ThemeProvider>());
		globe.reset();
		ASSERT_TRUE(dropped.expired());

		auto buffer = ReflowCommandBuffer {};
		dial->render(&buffer);

		const auto draws = [&buffer](ref<const engine::color> color_) {
			return std::ranges::any_of(buffer._opaque.vertices, [&color_](const auto& vertex_) {
				return vertex_.color.x == static_cast<u8>(color_.r) && vertex_.color.y == 0u && vertex_.color.z == 0u;
			});
		};
		EXPECT_TRUE(draws(faceColor) || draws(faceDisabledColor));
		EXPECT_TRUE(draws(needleColor));
		EXPECT_TRUE(draws(dotColor));
	}
}
