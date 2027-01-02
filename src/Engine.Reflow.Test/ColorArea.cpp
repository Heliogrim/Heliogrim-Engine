#include "pch.h"

/**/

#include "SliderFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		namespace key_code = ::hg::engine::input::key;
		namespace mod = ::hg::engine::input::mod;

		struct Sent {
			math::dvec2 position;
			InputChangePhase phase;
		};

		// An area of 100 x 100 with a handle of 12, so 1 px is 0.01 on both axes
		struct ColorArea :
			public ReflowModule::SliderFixture<Sent> {
			sptr<uikit::ColorArea> area;

			[[nodiscard]] sptr<uikit::SliderTrack> sliderTrack() const override {
				return nullptr;
			}

			void SetUp() override {
				SliderFixture::SetUp();

				auto theme = theming::Theme {};
				theme.addComponentStyle(UikitComponentNames::colorArea, sized(100.F, 100.F));
				auto handle = sized(12.F, 12.F);
				handle.paint.with<attr::PaintStyle::tint>(engine::color { 0.F, 0.F, 0.F, 0.F });
				auto hovered = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eHover } };
				hovered.paint.with<attr::PaintStyle::borderWidth>(5.F);
				handle.states.emplace_back(::hg::move(hovered));
				theme.addComponentStyle(UikitComponentNames::colorAreaHandle, ::hg::move(handle));

				// Both gradients faded while disabled, which only reaches them through the area
				auto faded = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eDisable } };
				faded.paint.with<attr::PaintStyle::tint>(engine::color { 255.F, 255.F, 255.F, 102.F });
				for (const auto name : { UikitComponentNames::colorAreaHue, UikitComponentNames::colorAreaShade }) {
					auto style = theming::ComponentStyle {};
					style.paint.with<attr::PaintStyle::tint>(engine::color { 255.F, 255.F, 255.F, 255.F });
					style.states.emplace_back(faded);
					theme.addComponentStyle(name, ::hg::move(style));
				}

				area = makeColorArea();
				area->onMove = [this](const math::dvec2 position_, const InputChangePhase phase_) {
					sent.emplace_back(Sent { position_, phase_ });
				};
				mountThemed(area, ::hg::move(theme));
			}

			// A new area in the place of a dropped one, under the same theme
			void remount() {
				area = makeColorArea();
				area->onMove = [this](const math::dvec2 position_, const InputChangePhase phase_) {
					sent.emplace_back(Sent { position_, phase_ });
				};
				provider->setChild(area);
				provider->cascadeContextChange(false);
				tick(window);
			}

			// Relative to the top left of the area
			void pressArea(const s32 x_, const s32 y_) {
				::hg::discard = mouse(x_, y_, true, ::hg::engine::input::mouse::left);
			}

			void releaseArea(const s32 x_, const s32 y_) {
				::hg::discard = mouse(x_, y_, false, ::hg::engine::input::mouse::left);
			}

			void dragArea(const s32 x_, const s32 y_, const u16 modifier_ = 0u) {
				::hg::discard = move(
					static_cast<float>(x_),
					static_cast<float>(y_),
					::hg::engine::input::mouse::left,
					modifier_
				);
			}

			void put(const f64 x_, const f64 y_) {
				area->setAreaPosition({ x_, y_ });
				tick(window);
			}

			[[nodiscard]] sptr<Widget> handle() const {
				return (*area->children())[2];
			}

			void expectTint(const f32 red_, const f32 green_, const f32 blue_, const f32 alpha_ = 255.F) const {
				const auto surface = Cast<uikit::Surface>(handle());
				ASSERT_NE(surface, nullptr);
				const auto tint = surface->getStyleAttributes().valueOf<attr::PaintStyle::tint>();
				EXPECT_EQ(tint.x, red_);
				EXPECT_EQ(tint.y, green_);
				EXPECT_EQ(tint.z, blue_);
				EXPECT_EQ(tint.w, alpha_);
			}

			void expectAt(const math::dvec2 position_, const f64 x_, const f64 y_) const {
				EXPECT_NEAR(position_.x, x_, 1e-12);
				EXPECT_NEAR(position_.y, y_, 1e-12);
			}

			void expectSent(const size_t index_, const f64 x_, const f64 y_, const InputChangePhase phase_) const {
				ASSERT_GT(sent.size(), index_);
				expectAt(sent[index_].position, x_, y_);
				EXPECT_EQ(sent[index_].phase, phase_);
			}

			[[nodiscard]] bool focused() const {
				return static_cast<bool>(area->styleStates() & InteractiveStateFlagBits::eFocus);
			}
		};
	}

	TEST_F(ColorArea, PressPicksAndDragsOn) {
		ASSERT_EQ(area->getLayoutState().layoutOffset.x, 0.F);
		ASSERT_EQ(area->getLayoutState().layoutOffset.y, 0.F);
		ASSERT_EQ(area->getLayoutState().layoutSize.x, 100.F);
		ASSERT_EQ(area->getLayoutState().layoutSize.y, 100.F);

		pressArea(50, 25);
		expectSent(0u, 0.5, 0.75, InputChangePhase::eLive);
		EXPECT_TRUE(focused());
		EXPECT_EQ(router.captured(), area);

		dragArea(60, 35);
		expectSent(1u, 0.6, 0.65, InputChangePhase::eLive);

		releaseArea(60, 35);
		expectSent(2u, 0.6, 0.65, InputChangePhase::eCommit);
		EXPECT_EQ(sent.size(), 3u);
		EXPECT_FALSE(area->isHeld());
	}

	TEST_F(ColorArea, HandleShowsTheColourBelowItsCentre) {
		put(0., 1.);
		expectTint(255.F, 255.F, 255.F);
		put(1., 1.);
		expectTint(255.F, 0.F, 0.F);
		put(0., 0.);
		expectTint(0.F, 0.F, 0.F);
		put(1., 0.);
		expectTint(0.F, 0.F, 0.F);

		put(1., 1.);
		area->setHue(120.);
		tick(window);
		expectTint(0.F, 255.F, 0.F);

		pressArea(0, 0);
		expectTint(255.F, 255.F, 255.F);
		releaseArea(0, 0);

		put(1., 1.);
		area->setStyleState(InteractiveStateFlagBits::eDisable, true);
		tick(window);
		expectTint(0.F, 0.F, 0.F, 0.F);
		area->setHue(0.);
		tick(window);
		expectTint(0.F, 0.F, 0.F, 0.F);

		area->setStyleState(InteractiveStateFlagBits::eDisable, false);
		tick(window);
		expectTint(255.F, 0.F, 0.F);
	}

	TEST_F(ColorArea, HoverReachesTheHandle) {
		put(0.5, 0.5);
		const auto surface = Cast<uikit::Surface>(handle());
		ASSERT_NE(surface, nullptr);
		const auto width = [&] {
			return surface->getStyleAttributes().valueOf<attr::PaintStyle::borderWidth>();
		};
		ASSERT_NE(width(), 5.F);

		// Beside the pin, the handle alone would not be under the pointer
		::hg::discard = move(20.F, 20.F, 0u);
		tick(window);
		EXPECT_EQ(width(), 5.F);
	}

	TEST_F(ColorArea, CornersAreReached) {
		struct Row {
			s32 x;
			s32 y;
			f64 saturation;
			f64 value;
		};
		constexpr Row rows[] {
			{ 300, 0, 1., 1. },
			{ 300, 230, 1., 0. },
			{ 0, 230, 0., 0. },
			{ 0, 0, 0., 1. }
		};

		for (const auto& row : rows) {
			put(0.5, 0.5);
			pressArea(50, 50);
			// Far outside; the release does not move it
			dragArea(row.x == 0 ? -500 : 900, row.y == 0 ? -500 : 900);
			releaseArea(row.x, row.y);

			EXPECT_EQ(area->areaPosition().x, row.saturation) << row.x << ' ' << row.y;
			EXPECT_EQ(area->areaPosition().y, row.value) << row.x << ' ' << row.y;
		}
	}

	TEST_F(ColorArea, HandleHangsOverTheEdge) {
		put(1., 0.);

		// The part outside the area takes no press
		pressArea(103, 103);
		EXPECT_FALSE(area->isHeld());
		releaseArea(103, 103);

		// The part inside grabs the handle without a jump, and keeps the offset
		pressArea(96, 96);
		EXPECT_TRUE(area->isHeld());
		EXPECT_TRUE(sent.empty());
		dragArea(86, 86);
		expectSent(0u, 0.9, 0.1, InputChangePhase::eLive);
		releaseArea(86, 86);

		// Beside it in one axis only is not on it
		put(0.5, 0.5);
		sent.clear();
		pressArea(50, 60);
		expectSent(0u, 0.5, 0.4, InputChangePhase::eLive);
	}

	TEST_F(ColorArea, SetAreaPositionBounds) {
		put(2., -1.);
		EXPECT_EQ(area->areaPosition().x, 1.);
		EXPECT_EQ(area->areaPosition().y, 0.);

		put(std::numeric_limits<f64>::quiet_NaN(), std::numeric_limits<f64>::quiet_NaN());
		EXPECT_EQ(area->areaPosition().x, 0.);
		EXPECT_EQ(area->areaPosition().y, 0.);
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(ColorArea, KeysMoveBothAxes) {
		struct Row {
			u32 key;
			u16 modifier;
			f64 saturation;
			f64 value;
		};
		constexpr auto rows = std::array {
			Row { key_code::right, 0u, 0.51, 0.5 },
			Row { key_code::left, 0u, 0.49, 0.5 },
			Row { key_code::up, 0u, 0.5, 0.51 },
			Row { key_code::down, 0u, 0.5, 0.49 },
			Row { key_code::right, mod::shift, 0.501, 0.5 },
			Row { key_code::down, mod::ctrl, 0.5, 0.4 },
			Row { key_code::pageUp, 0u, 0.5, 0.6 },
			Row { key_code::pageDown, mod::shift, 0.5, 0.4 },
			Row { key_code::home, 0u, 0., 0.5 },
			Row { key_code::end, 0u, 1., 0.5 }
		};

		tap(key_code::tab);
		ASSERT_TRUE(focused());

		for (const auto& row : rows) {
			SCOPED_TRACE(row.key);
			put(0.5, 0.5);
			sent.clear();
			tap(row.key, row.modifier);

			ASSERT_EQ(sent.size(), 1u);
			expectSent(0u, row.saturation, row.value, InputChangePhase::eCommit);
		}

		// At the bound the key is taken and sends nothing
		sent.clear();
		EXPECT_EQ(key(key_code::end).response, EventResponse::eConsumed);
		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(key(key_code::a).response, EventResponse::eUnhandled);
	}

	TEST_F(ColorArea, EscapeEndsOnlyTheDrag) {
		put(0.2, 0.3);
		pressArea(50, 25);
		dragArea(60, 35);
		sent.clear();

		// A key does not cut into the gesture
		tap(key_code::right);
		EXPECT_TRUE(sent.empty());

		EXPECT_EQ(key(key_code::escape).response, EventResponse::eConsumed);
		ASSERT_EQ(sent.size(), 1u);
		expectSent(0u, 0.2, 0.3, InputChangePhase::eCancel);
		expectAt(area->areaPosition(), 0.2, 0.3);
		EXPECT_EQ(router.captured(), nullptr);
		EXPECT_TRUE(focused());

		EXPECT_EQ(key(key_code::escape).response, EventResponse::eUnhandled);
	}

	TEST_F(ColorArea, ModifiersScaleADrag) {
		put(0., 0.);
		pressArea(1, 99);
		dragArea(11, 99, mod::shift);
		expectSent(0u, 0.01, 0., InputChangePhase::eLive);

		// The change of the modifier alone moves nothing
		dragArea(11, 99, mod::ctrl);
		EXPECT_EQ(sent.size(), 1u);
		dragArea(16, 99, mod::ctrl);
		expectSent(1u, 0.51, 0., InputChangePhase::eLive);
		releaseArea(16, 99);

		put(0., 0.);
		sent.clear();
		pressArea(1, 99);
		dragArea(1, 89, mod::ctrl);
		expectSent(0u, 0., 1., InputChangePhase::eLive);
	}

	TEST_F(ColorArea, MoveWithoutButtonCancels) {
		pressArea(50, 25);
		ASSERT_TRUE(area->isDragging());

		::hg::discard = move(60.F, 35.F, 0u);

		ASSERT_EQ(sent.size(), 2u);
		expectSent(1u, 0., 0., InputChangePhase::eCancel);
		EXPECT_FALSE(area->isHeld());
		EXPECT_EQ(router.captured(), nullptr);
	}

	TEST_F(ColorArea, BlurAndDisableCancel) {
		pressArea(50, 25);
		router.blur(window);
		expectSent(1u, 0., 0., InputChangePhase::eCancel);
		releaseArea(50, 25);

		sent.clear();
		pressArea(50, 25);
		area->setStyleState(InteractiveStateFlagBits::eDisable, true);
		expectSent(1u, 0., 0., InputChangePhase::eCancel);
		releaseArea(50, 25);

		pressArea(50, 25);
		EXPECT_EQ(sent.size(), 2u);
		EXPECT_FALSE(area->isHeld());
	}

	TEST_F(ColorArea, LockTakesNoFocus) {
		pressArea(50, 25);
		sent.clear();
		area->setLocked(true);
		ASSERT_EQ(sent.size(), 1u);
		expectSent(0u, 0., 0., InputChangePhase::eCancel);
		releaseArea(50, 25);

		// As on a disabled input, the focus stays and the keys do nothing
		EXPECT_TRUE(focused());
		EXPECT_EQ(key(key_code::right).response, EventResponse::eUnhandled);

		router.blur(window);
		pressArea(50, 25);
		releaseArea(50, 25);
		tap(key_code::tab);
		EXPECT_FALSE(focused());
		EXPECT_EQ(sent.size(), 1u);

		area->setLocked(false);
		tap(key_code::tab);
		EXPECT_TRUE(focused());
	}

	TEST_F(ColorArea, DropInsideAHandlerIsSafe) {
		auto dropped = WeakPtr<uikit::ColorArea> {};
		const auto drop = [this, &dropped](const math::dvec2, const InputChangePhase) {
			dropped = area;
			provider->setChild(make_sptr<ThemeProvider>());
			area.reset();
			EXPECT_FALSE(dropped.expired());
		};

		tap(key_code::tab);
		area->onMove = drop;
		// Without the router, which holds the path of an event itself
		auto* const raw = area.get();
		raw->invokeOnKeyDown(KeyboardEvent { key_code::right, true, 0u });
		EXPECT_EQ(area, nullptr);
		EXPECT_TRUE(dropped.expired());
	}

	TEST_F(ColorArea, DropInsideAPressHandlerIsSafe) {
		auto dropped = WeakPtr<uikit::ColorArea> {};
		area->onMove = [this, &dropped](const math::dvec2, const InputChangePhase) {
			dropped = area;
			provider->setChild(make_sptr<ThemeProvider>());
			area.reset();
			EXPECT_FALSE(dropped.expired());
		};
		auto* const raw = area.get();
		raw->invokeOnMouseButtonDown(
			MouseEvent { math::ivec2 { 50, 25 }, ::hg::engine::input::mouse::left, 0u, true }
		);
		EXPECT_EQ(area, nullptr);
		EXPECT_TRUE(dropped.expired());
	}

	TEST_F(ColorArea, DropInsideAnEndOrALiveMoveIsSafe) {
		struct Row {
			const char* name;
			std::function<void()> end;
		};
		const auto rows = std::array {
			Row { "escape", [this] { tap(key_code::escape); } },
			Row { "blur", [this] { router.blur(window); } },
			Row { "disable", [this] { area->setStyleState(InteractiveStateFlagBits::eDisable, true); } },
			Row { "lock", [this] { area->setLocked(true); } },
			Row { "lost button", [this] { ::hg::discard = move(60.F, 35.F, 0u); } },
			Row { "cancel", [this] { area->cancelDrag(); } },
			Row { "live move", [this] { dragArea(60, 35); } }
		};

		for (const auto& row : rows) {
			SCOPED_TRACE(row.name);
			remount();
			pressArea(50, 25);
			ASSERT_TRUE(area->isDragging());

			auto dropped = WeakPtr<uikit::ColorArea> {};
			area->onMove = [this, &dropped](const math::dvec2, const InputChangePhase) {
				dropped = area;
				provider->setChild(make_sptr<ThemeProvider>());
				area.reset();
				EXPECT_FALSE(dropped.expired());
			};
			row.end();

			EXPECT_EQ(area, nullptr);
			EXPECT_TRUE(dropped.expired());
			releaseArea(60, 35);
		}
	}

	TEST_F(ColorArea, CancelDragEndsTheGesture) {
		pressArea(50, 25);
		sent.clear();
		area->cancelDrag();
		ASSERT_EQ(sent.size(), 1u);
		expectSent(0u, 0., 0., InputChangePhase::eCancel);
		EXPECT_FALSE(area->isHeld());

		releaseArea(50, 25);
		area->cancelDrag();
		EXPECT_EQ(sent.size(), 1u);
	}

	TEST_F(ColorArea, ReleaseAtTheStartCancels) {
		// On the handle, away and back
		pressArea(1, 99);
		dragArea(11, 89);
		dragArea(1, 99);
		sent.clear();
		releaseArea(1, 99);

		ASSERT_EQ(sent.size(), 1u);
		expectSent(0u, 0., 0., InputChangePhase::eCancel);
	}

	TEST_F(ColorArea, PressAfterALostReleaseStartsOver) {
		pressArea(50, 25);
		sent.clear();
		pressArea(60, 35);
		releaseArea(60, 35);

		ASSERT_EQ(sent.size(), 3u);
		expectSent(0u, 0., 0., InputChangePhase::eCancel);
		expectSent(1u, 0.6, 0.65, InputChangePhase::eLive);
		expectSent(2u, 0.6, 0.65, InputChangePhase::eCommit);
	}

	TEST_F(ColorArea, PositionFromOutsideDuringADrag) {
		pressArea(50, 25);
		sent.clear();
		put(0.1, 0.2);
		EXPECT_TRUE(area->isDragging());
		EXPECT_TRUE(sent.empty());

		// The release commits it
		releaseArea(50, 25);
		ASSERT_EQ(sent.size(), 1u);
		expectSent(0u, 0.1, 0.2, InputChangePhase::eCommit);

		// The next move goes back to the mouse, a cancel to the old start
		pressArea(50, 25);
		put(0.3, 0.3);
		sent.clear();
		dragArea(60, 35);
		expectSent(0u, 0.6, 0.65, InputChangePhase::eLive);
		tap(key_code::escape);
		expectSent(1u, 0.1, 0.2, InputChangePhase::eCancel);
	}

	TEST_F(ColorArea, HueAndShadeArePainted) {
		const auto paint = [this](const size_t index_) {
			auto buffer = ReflowCommandBuffer {};
			(*area->children())[index_]->render(&buffer);
			return buffer;
		};

		area->setHue(120.);
		tick(window);

		const auto hue = paint(0u);
		auto left = 0u;
		auto right = 0u;
		for (const auto& vertex : hue._opaque.vertices) {
			if (vertex.position.x == 0.F) {
				EXPECT_EQ(vertex.color.x, 255u);
				EXPECT_EQ(vertex.color.y, 255u);
				EXPECT_EQ(vertex.color.z, 255u);
				++left;

			} else if (vertex.position.x == 100.F) {
				EXPECT_EQ(vertex.color.x, 0u);
				EXPECT_EQ(vertex.color.y, 255u);
				EXPECT_EQ(vertex.color.z, 0u);
				++right;
			}
		}
		EXPECT_GT(left, 0u);
		EXPECT_GT(right, 0u);

		const auto shade = paint(1u);
		auto top = 0u;
		auto bottom = 0u;
		for (const auto& vertex : shade._alpha.vertices) {
			EXPECT_EQ(vertex.color.x + vertex.color.y + vertex.color.z, 0u);
			if (vertex.position.y == 0.F) {
				EXPECT_EQ(vertex.color.w, 0u);
				++top;

			} else if (vertex.position.y == 100.F) {
				EXPECT_EQ(vertex.color.w, 255u);
				++bottom;
			}
		}
		EXPECT_GT(top, 0u);
		EXPECT_GT(bottom, 0u);

		/* The same hue again marks nothing. */

		const auto& huePaint = (*area->children())[0];
		::hg::discard = huePaint->clearRenderPending();
		area->setHue(120.);
		EXPECT_FALSE(huePaint->clearRenderPending());

		area->setHue(240.);
		EXPECT_TRUE(huePaint->clearRenderPending());

		// A hue which is no number is the one of red
		area->setHue(std::numeric_limits<f64>::quiet_NaN());
		tick(window);
		auto reds = 0u;
		for (const auto& vertex : paint(0u)._opaque.vertices) {
			if (vertex.position.x == 100.F) {
				EXPECT_EQ(vertex.color.x, 255u);
				EXPECT_EQ(vertex.color.y, 0u);
				EXPECT_EQ(vertex.color.z, 0u);
				++reds;
			}
		}
		EXPECT_GT(reds, 0u);
	}

	TEST_F(ColorArea, ADisabledAreaFadesBothGradients) {
		const auto strongest = [this](const size_t index_) {
			auto buffer = ReflowCommandBuffer {};
			(*area->children())[index_]->render(&buffer);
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

		area->setStyleState(InteractiveStateFlagBits::eDisable, true);
		tick(window);
		EXPECT_NEAR(strongest(0u), 102u, 1u);
		EXPECT_NEAR(strongest(1u), 102u, 1u);

		area->setStyleState(InteractiveStateFlagBits::eDisable, false);
		tick(window);
		EXPECT_EQ(strongest(0u), 255u);
		EXPECT_EQ(strongest(1u), 255u);
	}

	TEST_F(ColorArea, OtherMouseButtonsDoNothing) {
		constexpr u32 other = 2u;

		::hg::discard = mouse(50, 25, true, other);
		::hg::discard = mouse(50, 25, false, other);
		EXPECT_TRUE(sent.empty());

		pressArea(50, 25);
		sent.clear();
		::hg::discard = mouse(50, 25, false, other);
		EXPECT_TRUE(sent.empty());
		EXPECT_TRUE(area->isDragging());
	}

	TEST_F(ColorArea, NoRoomTakesNoPress) {
		pressArea(50, 25);
		sent.clear();
		auto theme = theming::Theme {};
		theme.addComponentStyle(UikitComponentNames::colorArea, sized(0.F, 0.F));
		useTheme(::hg::move(theme));
		provider->cascadeContextChange(false);
		tick(window);

		dragArea(60, 30);
		EXPECT_TRUE(sent.empty());

		releaseArea(60, 30);
		sent.clear();
		const auto reply = area->invokeOnMouseButtonDown(
			MouseEvent { math::ivec2 {}, ::hg::engine::input::mouse::left, 0u, true }
		);
		EXPECT_FALSE(reply.isConsumed());
		EXPECT_TRUE(sent.empty());
		EXPECT_FALSE(area->isDragging());
	}

}
