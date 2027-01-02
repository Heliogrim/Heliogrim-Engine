#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>

#include "DeathProbe.hpp"
#include "SliderFixture.hpp"
#include "WidgetTestKit.hpp"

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

		namespace key_code = ::hg::engine::input::key;

		void expectColor(ref<const math::dvec3> color_, const f64 r_, const f64 g_, const f64 b_) {
			EXPECT_DOUBLE_EQ(color_.x, r_);
			EXPECT_DOUBLE_EQ(color_.y, g_);
			EXPECT_DOUBLE_EQ(color_.z, b_);
		}

		[[nodiscard]] math::dvec3 greyOf(const f64 byte_) {
			return math::srgbToLinear(math::dvec3 { byte_ / 255., byte_ / 255., byte_ / 255. });
		}

		// Sent is the colour of a pick
		struct ColorSwatch :
			ReflowModule::SliderFixture<math::dvec3> {
			SharedPtr<uikit::ColorSwatch> swatch {};

			[[nodiscard]] sptr<uikit::SliderTrack> sliderTrack() const override {
				return nullptr;
			}

			void SetUp() override {
				SliderFixture::SetUp();

				auto theme = theming::Theme {};
				auto style = sized(20.F, 20.F);
				// The colour of the swatch has to win over this
				style.paint.with<attr::PaintStyle::tint>(engine::color { 1.F, 2.F, 3.F, 255.F });
				auto focus = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eFocus } };
				focus.paint.with<attr::PaintStyle::ringColor>(engine::color { 7.F, 8.F, 9.F, 255.F });
				focus.paint.with<attr::PaintStyle::ringWidth>(2.F);
				style.states.emplace_back(::hg::move(focus));
				theme.addComponentStyle(UikitComponentNames::colorSwatch, ::hg::move(style));
				auto empty = theming::ComponentStyle {};
				empty.paint.with<attr::PaintStyle::tint>(engine::color { 4.F, 5.F, 6.F, 255.F });
				theme.addComponentStyle(UikitComponentNames::colorSwatchEmpty, ::hg::move(empty));

				swatch = makeColorSwatch(UikitComponentNames::colorSwatch);
				// In a holder, the root itself gets the whole window
				auto holder = make_sptr<uikit::Stack>();
				holder->addChild(swatch);
				mountThemed(holder, ::hg::move(theme));
			}

			void pickable() {
				swatch->setColor(Some(math::dvec3 { 1., 0.5, 0.25 }));
				swatch->onPick = [this](const math::dvec3 linear_) { sent.emplace_back(linear_); };
				tick(window);
			}

			void expectDrawn(const u8 r_, const u8 g_, const u8 b_) {
				tick(window);
				auto buffer = ReflowCommandBuffer {};
				swatch->render(&buffer);

				auto vertices = 0uLL;
				for (const auto* batch : { &buffer._opaque, &buffer._alpha }) {
					for (const auto& vertex : batch->vertices) {
						EXPECT_EQ(vertex.color.x, r_);
						EXPECT_EQ(vertex.color.y, g_);
						EXPECT_EQ(vertex.color.z, b_);
						++vertices;
					}
				}
				EXPECT_NE(vertices, 0uLL);
			}

			[[nodiscard]] bool drawsRing() {
				tick(window);
				auto buffer = ReflowCommandBuffer {};
				swatch->render(&buffer);

				for (const auto* batch : { &buffer._opaque, &buffer._alpha }) {
					for (const auto& vertex : batch->vertices) {
						if (vertex.color.x == 7u && vertex.color.y == 8u && vertex.color.z == 9u) {
							return true;
						}
					}
				}
				return false;
			}

			[[nodiscard]] EventReply click() {
				const auto centre = centreOf(swatch);
				const auto x = static_cast<s32>(centre.x);
				const auto y = static_cast<s32>(centre.y);
				auto reply = mouse(x, y, true, ::hg::engine::input::mouse::left);
				::hg::discard = mouse(x, y, false, ::hg::engine::input::mouse::left);
				return reply;
			}
		};
	}

	TEST(RecentColors, NewestFirstWithoutDoubles) {
		auto recent = RecentColors {};
		recent.add({ 1., 0., 0. });
		recent.add({ 0., 1., 0. });
		ASSERT_EQ(recent.colors().size(), 2uLL);
		expectColor(recent.colors()[0], 0., 1., 0.);
		expectColor(recent.colors()[1], 1., 0., 0.);
		EXPECT_EQ(recent.revision(), 2u);

		// The same hex, not the same value
		recent.add({ 1., 1e-7, 0. });
		ASSERT_EQ(recent.colors().size(), 2uLL);
		expectColor(recent.colors()[0], 1., 1e-7, 0.);
		expectColor(recent.colors()[1], 0., 1., 0.);
		EXPECT_EQ(recent.revision(), 3u);

		// The front colour again changes nothing
		recent.add({ 1., 1e-7, 0. });
		EXPECT_EQ(recent.revision(), 3u);
	}

	TEST(RecentColors, SeventhFallsOut) {
		auto recent = RecentColors {};
		for (auto i = 0; i < 7; ++i) {
			recent.add({ 1., static_cast<f64>(i) / 8., 0. });
		}
		ASSERT_EQ(recent.colors().size(), 6uLL);
		expectColor(recent.colors().front(), 1., 6. / 8., 0.);
		expectColor(recent.colors().back(), 1., 1. / 8., 0.);
	}

	TEST(RecentColors, StoresTheTint) {
		auto recent = RecentColors {};
		recent.add({ 0.2, 0.1, 0.05 });
		ASSERT_EQ(recent.colors().size(), 1uLL);
		expectColor(recent.colors()[0], 1., 0.5, 0.25);
	}

	TEST(RecentColors, BlackIsIgnored) {
		auto recent = RecentColors {};
		recent.add({ 0., 0., 0. });
		recent.add({ std::numeric_limits<f64>::quiet_NaN(), 1., 1. });
		recent.add({ 1., std::numeric_limits<f64>::infinity(), 1. });
		EXPECT_TRUE(recent.colors().empty());
		EXPECT_EQ(recent.revision(), 0u);
	}

	TEST_F(ColorSwatch, DrawsWhatTheHexSays) {
		swatch->setColor(Some(greyOf(128.)));
		expectDrawn(128u, 128u, 128u);
		// Rounded, not cut
		swatch->setColor(Some(greyOf(127.6)));
		expectDrawn(128u, 128u, 128u);
	}

	TEST_F(ColorSwatch, EmptyTakesNoFocus) {
		swatch->onPick = [this](const math::dvec3 linear_) { sent.emplace_back(linear_); };
		EXPECT_FALSE(swatch->isFocusable());
		EXPECT_FALSE(click().isConsumed());
		expectDrawn(4u, 5u, 6u);
		// The well has the size of a colour
		const auto well = swatch->children()->front();
		for (const auto& widget : { SharedPtr<Widget> { swatch }, well }) {
			EXPECT_EQ(widget->getLayoutState().layoutSize.x, 20.F);
			EXPECT_EQ(widget->getLayoutState().layoutSize.y, 20.F);
		}

		swatch->setColor(Some(math::dvec3 { 1., 1., 1. }));
		EXPECT_TRUE(swatch->isFocusable());
		swatch->setColor(None);
		EXPECT_FALSE(swatch->color().has_value());
		expectDrawn(4u, 5u, 6u);
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(ColorSwatch, EnterPicks) {
		// A field without a handler is no button
		swatch->setColor(Some(math::dvec3 { 1., 0.5, 0.25 }));
		EXPECT_FALSE(swatch->isFocusable());
		EXPECT_FALSE(click().isConsumed());

		pickable();
		EXPECT_TRUE(swatch->isFocusable());
		EXPECT_TRUE(click().isConsumed());
		ASSERT_EQ(sent.size(), 1uLL);
		expectColor(sent.back(), 1., 0.5, 0.25);

		tap(key_code::enter);
		EXPECT_EQ(sent.size(), 2uLL);
		tap(key_code::space);
		EXPECT_EQ(sent.size(), 3uLL);
		tap(key_code::kpEnter);
		EXPECT_EQ(sent.size(), 4uLL);
	}

	TEST_F(ColorSwatch, FocusReachesTheSurface) {
		pickable();
		EXPECT_FALSE(drawsRing());
		// By key, a pointer would restyle the surface with its own hover
		tap(key_code::tab);
		EXPECT_TRUE(drawsRing());
	}

	TEST_F(ColorSwatch, DropInsideThePickIsSafe) {
		pickable();

		bool running = false;
		bool diedInside = false;
		auto probe = make_sptr<ReflowModule::DeathProbe>([&running] { return running; }, diedInside);
		std::weak_ptr<Widget> dropped = swatch;

		swatch->onPick = [this, &running, &dropped, held = ::hg::move(probe)](const math::dvec3) {
			auto& inside = running;
			const auto& weak = dropped;
			inside = true;
			swatch->onPick = nullptr;
			provider->setChild(make_sptr<ThemeProvider>());
			swatch.reset();
			EXPECT_FALSE(weak.expired());
			inside = false;
		};

		// Without the router, which holds the path of an event itself
		auto* const raw = swatch.get();
		provider->setChild(make_sptr<ThemeProvider>());
		raw->invokeOnKeyDown(KeyboardEvent { key_code::enter, true, 0u });

		EXPECT_FALSE(diedInside);
		EXPECT_TRUE(dropped.expired());
	}

	TEST_F(ColorSwatch, ReleaseAfterAPressElsewhereDoesNotPick) {
		pickable();

		::hg::discard = mouse(100, 100, true, ::hg::engine::input::mouse::left);
		const auto centre = ::hg::test::centreOf(swatch);
		::hg::discard = mouse(centre.x, centre.y, false, ::hg::engine::input::mouse::left);

		EXPECT_TRUE(sent.empty());
	}

	TEST_F(ColorSwatch, OnlyTheLeftButtonPicks) {
		pickable();
		const auto centre = ::hg::test::centreOf(swatch);

		EXPECT_FALSE(mouse(centre.x, centre.y, true, 2u).isConsumed());
		EXPECT_FALSE(mouse(centre.x, centre.y, false, 2u).isConsumed());
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(ColorSwatch, DisabledTakesNoPick) {
		pickable();
		swatch->setStyleState(InteractiveStateFlagBits::eDisable, true);

		EXPECT_FALSE(swatch->isFocusable());
		EXPECT_FALSE(click().isConsumed());
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(ColorSwatch, SameColourIsNotPaintedAgain) {
		const auto surface = swatch->children()->front();
		for (const auto red : { 1., std::numeric_limits<f64>::quiet_NaN() }) {
			SCOPED_TRACE(red);
			const auto colour = math::dvec3 { red, 0.5, 0.25 };
			swatch->setColor(Some(colour));
			::hg::discard = surface->clearRenderPending();
			swatch->setColor(Some(colour));
			EXPECT_FALSE(surface->clearRenderPending());
		}
	}

}
