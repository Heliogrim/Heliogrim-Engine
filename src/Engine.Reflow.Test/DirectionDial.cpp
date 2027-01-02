#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>

#include "RouterFixture.hpp"
#include "WidgetTestKit.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		// One opaque colour per part, so a vertex names what it belongs to
		constexpr auto edgeColor = engine::color { 10.F, 0.F, 0.F, 255.F };
		constexpr auto gridColor = engine::color { 20.F, 0.F, 0.F, 255.F };
		constexpr auto needleColor = engine::color { 30.F, 0.F, 0.F, 255.F };
		constexpr auto needleBackColor = engine::color { 40.F, 0.F, 0.F, 255.F };
		constexpr auto dotColor = engine::color { 50.F, 0.F, 0.F, 255.F };
		constexpr auto dotBackColor = engine::color { 60.F, 0.F, 0.F, 255.F };
		constexpr auto mixedColor = engine::color { 70.F, 0.F, 0.F, 255.F };
		constexpr auto ringColor = engine::color { 80.F, 0.F, 0.F, 255.F };
		constexpr auto gridDisabledColor = engine::color { 90.F, 0.F, 0.F, 255.F };
		constexpr auto needleDisabledColor = engine::color { 100.F, 0.F, 0.F, 255.F };
		constexpr auto dotDisabledColor = engine::color { 110.F, 0.F, 0.F, 255.F };

		[[nodiscard]] theming::ComponentStyle round(
			const f32 side_,
			ref<const engine::color> fill_,
			ref<const engine::color> border_,
			const f32 width_
		) {
			auto style = sized(side_, side_);
			style.paint.with<attr::PaintStyle::tint>(fill_);
			style.paint.with<attr::PaintStyle::borderRadius>(math::fvec4 { side_ * 0.5F });
			style.paint.with<attr::PaintStyle::borderColor>(border_);
			style.paint.with<attr::PaintStyle::borderWidth>(width_);
			return style;
		}

		[[nodiscard]] theming::ComponentStyle stroke(ref<const engine::color> color_, const f32 width_) {
			auto style = theming::ComponentStyle {};
			style.paint.with<attr::PaintStyle::borderColor>(color_);
			style.paint.with<attr::PaintStyle::borderWidth>(width_);
			return style;
		}

		[[nodiscard]] bool hasColor(ref<const engine::color> color_, const auto& vertex_) {
			return vertex_.color.x == static_cast<u8>(color_.r) && vertex_.color.w == static_cast<u8>(color_.a) &&
				vertex_.color.y == 0u && vertex_.color.z == 0u;
		}

		[[nodiscard]] theming::ComponentStyle disabling(theming::ComponentStyle style_, ref<const engine::color> color_) {
			auto layer = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eDisable } };
			layer.paint.with<attr::PaintStyle::tint>(color_);
			layer.paint.with<attr::PaintStyle::borderColor>(color_);
			style_.states.emplace_back(::hg::move(layer));
			return style_;
		}

		// Positions of the vertices of one colour, and where the first and the last of them are in draw order
		struct Part {
			std::vector<math::vec2> points {};
			size_t first = 0uz;
			size_t last = 0uz;

			[[nodiscard]] math::vec2 middle() const {
				auto low = points.front();
				auto high = points.front();
				for (const auto& p : points) {
					low = { std::min(low.x, p.x), std::min(low.y, p.y) };
					high = { std::max(high.x, p.x), std::max(high.y, p.y) };
				}
				return (low + high) * 0.5F;
			}
		};

		// The face has 56 in a box of 64, the dot 8.
		// The test program loads no UI font, so the "N" draws no glyph: its box and draw order are not covered
		struct DirectionDial :
			public ReflowModule::RouterFixture {
			sptr<uikit::ThemeProvider> provider = make_sptr<uikit::ThemeProvider>();
			sptr<uikit::DirectionDial> dial;

			void SetUp() override {
				RouterFixture::SetUp();

				auto theme = theming::Theme {};
				theme.addComponentStyle(UikitComponentNames::directionGlobe, sized(64.F, 64.F));

				auto face = round(56.F, engine::color { 5.F, 0.F, 0.F, 255.F }, edgeColor, 1.F);
				auto focus = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eFocus } };
				focus.paint.with<attr::PaintStyle::ringColor>(ringColor);
				focus.paint.with<attr::PaintStyle::ringWidth>(3.F);
				face.states.emplace_back(::hg::move(focus));
				theme.addComponentStyle(UikitComponentNames::directionGlobeFace, ::hg::move(face));

				theme.addComponentStyle(
					UikitComponentNames::directionGlobeGrid,
					disabling(stroke(gridColor, 1.F), gridDisabledColor)
				);
				theme.addComponentStyle(
					UikitComponentNames::directionGlobeNeedle,
					disabling(stroke(needleColor, 2.F), needleDisabledColor)
				);
				theme.addComponentStyle(UikitComponentNames::directionGlobeNeedleBack, stroke(needleBackColor, 2.F));
				theme.addComponentStyle(
					UikitComponentNames::directionGlobeDot,
					disabling(round(8.F, dotColor, dotColor, 0.F), dotDisabledColor)
				);
				theme.addComponentStyle(
					UikitComponentNames::directionGlobeDotBack,
					round(8.F, dotBackColor, dotBackColor, 0.F)
				);
				theme.addComponentStyle(
					UikitComponentNames::directionGlobeDotMixed,
					round(8.F, engine::color { 0.F, 0.F, 0.F, 0.F }, mixedColor, 1.F)
				);

				dial = makeDirectionDial();
				provider->setChild(dial);
				auto themes = Vector<theming::Theme> {};
				themes.emplace_back(::hg::move(theme));
				provider->setProviderThemes(::hg::move(themes));
				provider->cascadeContextChange(false);
				mount(provider);
				tick(window);
			}

			void put(const f64 azimuth_, const f64 elevation_) {
				dial->setAngles({ azimuth_, elevation_ });
				tick(window);
			}

			[[nodiscard]] ReflowCommandBuffer draw() const {
				auto buffer = ReflowCommandBuffer {};
				dial->render(&buffer);
				return buffer;
			}

			[[nodiscard]] Part part(ref<const engine::color> color_) const {
				const auto buffer = draw();
				auto result = Part {};
				auto index = 0uz;
				for (const auto& v : buffer._opaque.vertices) {
					if (hasColor(color_, v)) {
						if (result.points.empty()) {
							result.first = index;
						}
						result.last = index;
						result.points.emplace_back(v.position);
					}
					++index;
				}
				return result;
			}

			// The needle vertex farthest from the dot
			[[nodiscard]] math::vec2 tipOf(ref<const Part> needle_, const math::vec2 dot_) const {
				return std::ranges::max(needle_.points, {}, [dot_](const math::vec2 p_) {
					return std::hypot(p_.x - dot_.x, p_.y - dot_.y);
				});
			}
		};
	}

	TEST_F(DirectionDial, DotStandsWhereTheMockupHasIt) {
		ASSERT_EQ(dial->getLayoutState().layoutOffset.x, 0.F);
		ASSERT_EQ(dial->getLayoutState().layoutOffset.y, 0.F);
		ASSERT_EQ(dial->radius(), 28.F);

		put(142., 38.);
		const auto dot = part(dotColor);
		ASSERT_FALSE(dot.points.empty());
		EXPECT_NEAR(dot.middle().x, 45.6F, 0.1F);
		EXPECT_NEAR(dot.middle().y, 14.8F, 0.1F);
	}

	TEST_F(DirectionDial, NeedleRunsThroughTheCentre) {
		put(142., 38.);
		const auto dot = part(dotColor);
		const auto needle = part(needleColor);
		ASSERT_FALSE(dot.points.empty());
		ASSERT_FALSE(needle.points.empty());

		const auto from = dot.middle();
		const auto tip = tipOf(needle, from);
		EXPECT_NEAR(tip.x, 27.5F, 0.1F);
		EXPECT_NEAR(tip.y, 37.7F, 0.1F);

		// The distance of the centre from the line of dot and tip
		const auto a = tip - from;
		const auto b = math::vec2 { 32.F, 32.F } - from;
		EXPECT_NEAR((a.x * b.y - a.y * b.x) / std::hypot(a.x, a.y), 0.F, 0.05F);
	}

	TEST_F(DirectionDial, BackIsDrawnUnderTheGrid) {
		put(0., 75.1);
		auto grid = part(gridColor);
		ASSERT_FALSE(grid.points.empty());
		for (const auto& color : { needleBackColor, dotBackColor }) {
			const auto mark = part(color);
			ASSERT_FALSE(mark.points.empty());
			EXPECT_LT(mark.last, grid.first);
		}
		EXPECT_TRUE(part(needleColor).points.empty());
		EXPECT_TRUE(part(dotColor).points.empty());

		put(180., -80.);
		grid = part(gridColor);
		for (const auto& color : { needleColor, dotColor }) {
			const auto mark = part(color);
			ASSERT_FALSE(mark.points.empty());
			EXPECT_GT(mark.first, grid.last);
		}
		EXPECT_TRUE(part(needleBackColor).points.empty());
		EXPECT_TRUE(part(dotBackColor).points.empty());
	}

	TEST_F(DirectionDial, DrawsInsideItsBox) {
		dial->setStyleState(InteractiveStateFlagBits::eFocus, true);
		for (auto azimuth = 0; azimuth < 360; azimuth += 15) {
			for (auto elevation = -90; elevation <= 90; elevation += 15) {
				put(azimuth, elevation);
				const auto buffer = draw();
				for (const auto* capture : { &buffer._opaque, &buffer._alpha }) {
					for (const auto& v : capture->vertices) {
						ASSERT_TRUE(
							v.position.x >= -1e-3F && v.position.x <= 64.001F &&
							v.position.y >= -1e-3F && v.position.y <= 64.001F
						) << azimuth << "/" << elevation << ": " << v.position.x << "," << v.position.y;
					}
				}
			}
		}

		// The ring is what reaches out farthest
		EXPECT_FALSE(part(ringColor).points.empty());
	}

	TEST_F(DirectionDial, SunAtTheFrontDrawsNoNaN) {
		put(142., 38.);
		ASSERT_FALSE(part(needleColor).points.empty());

		// At 180 the sun is in front of the globe, at 0 behind it
		for (const auto& [azimuth, dot, hidden] :
			{ std::tuple { 180., dotColor, dotBackColor }, std::tuple { 0., dotBackColor, dotColor } }) {
			put(azimuth, 0.);
			const auto buffer = draw();
			for (const auto* capture : { &buffer._opaque, &buffer._alpha }) {
				for (const auto& v : capture->vertices) {
					ASSERT_TRUE(std::isfinite(v.position.x) && std::isfinite(v.position.y)) << azimuth;
				}
			}
			EXPECT_TRUE(part(needleColor).points.empty()) << azimuth;
			EXPECT_TRUE(part(needleBackColor).points.empty()) << azimuth;
			EXPECT_FALSE(part(dot).points.empty()) << azimuth;
			EXPECT_TRUE(part(hidden).points.empty()) << azimuth;
		}
	}

	TEST_F(DirectionDial, MixedAndMissingHaveNoNeedle) {
		put(0., 75.1);
		ASSERT_FALSE(part(needleBackColor).points.empty());

		dial->setMixed(true);
		EXPECT_TRUE(dial->state().isAnyPending());
		tick(window);
		EXPECT_TRUE(part(needleColor).points.empty());
		EXPECT_TRUE(part(needleBackColor).points.empty());
		const auto mixed = part(mixedColor);
		ASSERT_FALSE(mixed.points.empty());
		EXPECT_NEAR(mixed.middle().x, 32.F, 0.1F);
		EXPECT_NEAR(mixed.middle().y, 32.F, 0.1F);
		EXPECT_GT(mixed.first, part(gridColor).last);

		dial->setMixed(false);
		EXPECT_TRUE(dial->state().isAnyPending());
		tick(window);
		ASSERT_FALSE(part(needleBackColor).points.empty());

		dial->setShown(false);
		EXPECT_TRUE(dial->state().isAnyPending());
		tick(window);
		for (const auto& color : { needleColor, needleBackColor, dotColor, dotBackColor, mixedColor }) {
			EXPECT_TRUE(part(color).points.empty());
		}
		EXPECT_FALSE(part(gridColor).points.empty());
	}

	TEST_F(DirectionDial, SameAnglesMarkNothing) {
		put(142., 38.);
		ASSERT_FALSE(dial->state().isAnyPending());

		dial->setAngles({ 142., 38. });
		EXPECT_FALSE(dial->state().isAnyPending());

		dial->setAngles({ 143., 38. });
		EXPECT_TRUE(dial->state().isAnyPending());
	}

	TEST_F(DirectionDial, LetterStandsOnTheMeridian) {
		const auto letter = (*dial->children())[4];
		ASSERT_EQ(Cast<uikit::Text>(letter)->getText(), "N");
		const auto& state = letter->getLayoutState();
		const auto middle = state.layoutOffset + state.layoutSize * 0.5F;
		EXPECT_NEAR(middle.x, 32.F, 0.1F);
		EXPECT_NEAR(middle.y, 32.F - 0.77F * 28.F, 0.1F);

		// The edge of the face is 1 px wide, both lines end at its inner side
		const auto grid = part(gridColor);
		ASSERT_FALSE(grid.points.empty());
		const auto [left, right] = std::ranges::minmax(grid.points | std::views::transform(&math::vec2::x));
		const auto [top, bottom] = std::ranges::minmax(grid.points | std::views::transform(&math::vec2::y));
		EXPECT_NEAR(left, 5.F, 1e-3F);
		EXPECT_NEAR(right, 59.F, 1e-3F);
		EXPECT_NEAR(top, 5.F, 1e-3F);
		EXPECT_NEAR(bottom, 59.F, 1e-3F);
		for (const auto& p : grid.points) {
			EXPECT_LE(std::hypot(p.x - 32.F, p.y - 32.F), 27.F + 0.5F + 1e-3F);
		}
	}

	TEST_F(DirectionDial, NonFiniteAngleShowsNoMarks) {
		constexpr auto nan = std::numeric_limits<f64>::quiet_NaN();
		constexpr auto infinity = std::numeric_limits<f64>::infinity();

		for (const auto& angles : { math::dvec2 { nan, 38. }, math::dvec2 { 142., infinity } }) {
			put(142., 38.);
			ASSERT_FALSE(part(dotColor).points.empty());

			dial->setAngles(angles);
			EXPECT_TRUE(dial->state().isAnyPending());
			tick(window);
			for (const auto& color : { needleColor, needleBackColor, dotColor, dotBackColor, mixedColor }) {
				EXPECT_TRUE(part(color).points.empty());
			}
			EXPECT_FALSE(part(gridColor).points.empty());
			const auto buffer = draw();
			for (const auto* capture : { &buffer._opaque, &buffer._alpha }) {
				for (const auto& v : capture->vertices) {
					ASSERT_TRUE(std::isfinite(v.position.x) && std::isfinite(v.position.y));
				}
			}

			dial->setAngles(angles);
			EXPECT_FALSE(dial->state().isAnyPending());
		}

		put(142., 38.);
		EXPECT_FALSE(part(needleColor).points.empty());
		EXPECT_FALSE(part(dotColor).points.empty());

		dial->setShown(false);
		put(nan, nan);
		put(142., 38.);
		EXPECT_TRUE(part(dotColor).points.empty());
	}

	TEST_F(DirectionDial, PartsFollowTheDisabledState) {
		put(142., 38.);
		ASSERT_TRUE(part(gridDisabledColor).points.empty());

		dial->setStyleState(InteractiveStateFlagBits::eDisable, true);
		tick(window);
		EXPECT_FALSE(part(gridDisabledColor).points.empty());
		EXPECT_FALSE(part(needleDisabledColor).points.empty());
		EXPECT_FALSE(part(dotDisabledColor).points.empty());
	}
}
