#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		[[nodiscard]] u32 coverCount(ref<const ReflowCommandBuffer> buffer_, const math::vec2 point_, ref<const engine::color> color_);

		[[nodiscard]] sptr<uikit::Paint> placedPaint(const math::vec2 offset_, const math::vec2 size_, ref<const PaintStyleAttributes> style_);

		[[nodiscard]] ReflowCommandBuffer render(const math::vec2 offset_, const math::vec2 size_, ref<const PaintStyleAttributes> style_);

		[[nodiscard]] engine::color red();

		[[nodiscard]] engine::color green();

		[[nodiscard]] PaintStyleAttributes style(ref<const engine::color> tint_, const math::fvec4 radius_, const f32 width_);

		[[nodiscard]] PaintStyleAttributes ornamented(
			const math::fvec4 radius_,
			ref<const engine::color> ring_,
			const f32 ringWidth_,
			ref<const engine::color> bar_,
			const f32 barWidth_
		);
	}

	TEST(PaintRender, BorderIsARing) {
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 20.F }, style(green(), {}, 2.F));
		EXPECT_EQ(coverCount(buffer, { 30.F, 20.F }, red()), 0u);
		EXPECT_EQ(coverCount(buffer, { 11.F, 20.F }, red()), 1u);
		EXPECT_EQ(coverCount(buffer, { 30.F, 20.F }, green()), 1u);
	}

	TEST(PaintRender, TintStaysInsideBorder) {
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 20.F }, style(green(), {}, 2.F));
		EXPECT_EQ(coverCount(buffer, { 11.F, 20.F }, green()), 0u);
	}

	TEST(PaintRender, TranslucentTintLeavesBorderBandClear) {
		const auto tint = engine::color { 0.F, 255.F, 0.F, 128.F };
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 20.F }, style(tint, {}, 2.F));
		EXPECT_EQ(coverCount(buffer, { 11.F, 20.F }, tint), 0u);
		EXPECT_EQ(coverCount(buffer, { 11.F, 20.F }, red()), 1u);
		EXPECT_EQ(coverCount(buffer, { 30.F, 20.F }, red()), 0u);
	}

	TEST(PaintRender, EachCornerUsesItsOwnRadius) {
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 20.F }, style(green(), { 0.F, 0.F, 0.F, 8.F }, 0.F));
		EXPECT_EQ(coverCount(buffer, { 10.5F, 10.5F }, green()), 1u);
		EXPECT_EQ(coverCount(buffer, { 10.5F, 29.5F }, green()), 0u);
		EXPECT_EQ(coverCount(buffer, { 49.5F, 10.5F }, green()), 1u);
		EXPECT_EQ(coverCount(buffer, { 12.F, 27.F }, green()), 1u);

		const auto topRight = render({ 10.F, 10.F }, { 40.F, 20.F }, style(green(), { 0.F, 8.F, 0.F, 0.F }, 0.F));
		EXPECT_EQ(coverCount(topRight, { 47.F, 13.F }, green()), 1u);
		EXPECT_EQ(coverCount(topRight, { 49.5F, 10.5F }, green()), 0u);

		const auto bottomRight = render({ 10.F, 10.F }, { 40.F, 20.F }, style(green(), { 0.F, 0.F, 8.F, 0.F }, 0.F));
		EXPECT_EQ(coverCount(bottomRight, { 47.F, 27.F }, green()), 1u);
		EXPECT_EQ(coverCount(bottomRight, { 49.5F, 29.5F }, green()), 0u);
	}

	TEST(PaintRender, RoundedRingHasNoGapsOrOverlaps) {
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 20.F }, style(green(), math::fvec4 { 6.F }, 1.F));
		for (auto y = 10.F; y <= 30.F; y += 0.5F) {
			for (auto x = 10.F; x <= 50.F; x += 0.5F) {
				EXPECT_LE(coverCount(buffer, { x, y }, red()) + coverCount(buffer, { x, y }, green()), 1u) << x << "," << y;
			}
		}

		for (const auto p : { math::vec2 { 10.5F, 20.F }, math::vec2 { 30.F, 10.5F }, math::vec2 { 49.5F, 20.F }, math::vec2 { 30.F, 29.5F } }) {
			EXPECT_EQ(coverCount(buffer, p, red()), 1u) << p.x << "," << p.y;
		}
	}

	TEST(PaintRender, OverwideBorderIsClampedToBox) {
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 4.F }, style(green(), {}, 3.F));
		for (const auto* capture : { &buffer._opaque, &buffer._alpha }) {
			for (const auto& v : capture->vertices) {
				EXPECT_GE(v.position.x, 10.F);
				EXPECT_LE(v.position.x, 50.F);
				EXPECT_GE(v.position.y, 10.F);
				EXPECT_LE(v.position.y, 14.F);
			}
		}

		EXPECT_EQ(coverCount(buffer, { 30.F, 12.F }, red()), 1u);
		EXPECT_EQ(coverCount(buffer, { 30.F, 12.F }, green()), 0u);
	}

	TEST(PaintRender, OverwideBorderWithRadiusStaysInBox) {
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 4.F }, style(green(), math::fvec4 { 6.F }, 3.F));
		for (const auto* capture : { &buffer._opaque, &buffer._alpha }) {
			for (const auto& v : capture->vertices) {
				EXPECT_GE(v.position.x, 10.F);
				EXPECT_LE(v.position.x, 50.F);
				EXPECT_GE(v.position.y, 10.F);
				EXPECT_LE(v.position.y, 14.F);
			}
		}

		// Inverted or overlapping geometry would cover a point twice.
		for (auto y = 10.25F; y < 14.F; y += 0.5F) {
			for (auto x = 10.25F; x < 50.F; x += 0.5F) {
				EXPECT_LE(coverCount(buffer, { x, y }, red()) + coverCount(buffer, { x, y }, green()), 1u) << x << "," << y;
			}
		}
		EXPECT_EQ(coverCount(buffer, { 30.F, 12.F }, red()), 1u);
	}

	TEST(PaintRender, CornerSmallerThanBorderIsSquare) {
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 20.F }, style(green(), math::fvec4 { 1.F }, 3.F));
		EXPECT_EQ(coverCount(buffer, { 10.5F, 10.5F }, red()), 1u);
		EXPECT_EQ(coverCount(buffer, { 12.F, 12.F }, red()), 1u);
		EXPECT_EQ(coverCount(buffer, { 12.F, 12.F }, green()), 0u);
	}

	TEST(PaintRender, FocusRingSitsOutsideTheBox) {
		const auto blue = engine::color { 0.F, 0.F, 255.F, 46.F };
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 20.F }, ornamented(math::fvec4 { 6.F }, blue, 3.F, red(), 0.F));
		EXPECT_EQ(coverCount(buffer, { 8.5F, 20.F }, blue), 1u);
		EXPECT_EQ(coverCount(buffer, { 11.F, 20.F }, blue), 0u);
		EXPECT_EQ(coverCount(buffer, { 30.F, 8.5F }, blue), 1u);

		for (const auto* capture : { &buffer._opaque, &buffer._alpha }) {
			for (const auto& v : capture->vertices) {
				if (v.color.z == 255u && v.color.w == 46u) {
					EXPECT_GE(v.position.x, 7.F - 1e-3F);
					EXPECT_LE(v.position.x, 53.F + 1e-3F);
					EXPECT_GE(v.position.y, 7.F - 1e-3F);
					EXPECT_LE(v.position.y, 33.F + 1e-3F);
				}
			}
		}
	}

	TEST(PaintRender, InsetBarHugsLeftEdge) {
		const auto frost = engine::color { 92.F, 200.F, 255.F, 255.F };
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 20.F }, ornamented(math::fvec4 { 6.F }, red(), 0.F, frost, 2.F));
		EXPECT_EQ(coverCount(buffer, { 11.F, 20.F }, frost), 1u);
		EXPECT_EQ(coverCount(buffer, { 13.F, 20.F }, frost), 0u);
		EXPECT_EQ(coverCount(buffer, { 10.5F, 15.F }, frost), 1u);
		EXPECT_EQ(coverCount(buffer, { 10.2F, 10.2F }, frost), 0u);
		EXPECT_EQ(coverCount(buffer, { 10.5F, 25.F }, frost), 1u);
		EXPECT_EQ(coverCount(buffer, { 10.2F, 29.8F }, frost), 0u);
	}

	TEST(PaintRender, ZeroSizeDrawsNothing) {
		const auto blue = engine::color { 0.F, 0.F, 255.F, 46.F };
		for (const auto size : { math::vec2 { 0.F, 20.F }, math::vec2 { 40.F, 0.F }, math::vec2 { 0.F, 0.F } }) {
			const auto buffer = render({ 10.F, 10.F }, size, ornamented(math::fvec4 { 6.F }, blue, 3.F, red(), 2.F));
			EXPECT_TRUE(buffer._opaque.vertices.empty());
			EXPECT_TRUE(buffer._alpha.vertices.empty());
		}
	}

	TEST(PaintRender, RingWithRadiusZeroKeepsSquareOuterCorner) {
		const auto blue = engine::color { 0.F, 0.F, 255.F, 46.F };
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 20.F }, ornamented(math::fvec4 { 0.F }, blue, 3.F, red(), 0.F));
		EXPECT_EQ(coverCount(buffer, { 7.5F, 7.5F }, blue), 1u);
		EXPECT_EQ(coverCount(buffer, { 52.5F, 32.5F }, blue), 1u);
		EXPECT_EQ(coverCount(buffer, { 30.F, 20.F }, blue), 0u);
	}

	TEST(PaintRender, BarWithRadiusZeroIsAPlainStrip) {
		const auto frost = engine::color { 92.F, 200.F, 255.F, 255.F };
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 20.F }, ornamented(math::fvec4 { 0.F }, red(), 0.F, frost, 2.F));
		EXPECT_EQ(coverCount(buffer, { 10.5F, 10.5F }, frost), 1u);
		EXPECT_EQ(coverCount(buffer, { 11.5F, 29.5F }, frost), 1u);
		EXPECT_EQ(coverCount(buffer, { 13.F, 20.F }, frost), 0u);
	}

	TEST(PaintRender, BarWiderThanCornerRadiusStaysInsideTheBox) {
		const auto frost = engine::color { 92.F, 200.F, 255.F, 255.F };
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 20.F }, ornamented(math::fvec4 { 2.F }, red(), 0.F, frost, 5.F));
		EXPECT_EQ(coverCount(buffer, { 12.F, 20.F }, frost), 1u);
		EXPECT_EQ(coverCount(buffer, { 14.F, 20.F }, frost), 1u);
		EXPECT_EQ(coverCount(buffer, { 16.F, 20.F }, frost), 0u);
		EXPECT_EQ(coverCount(buffer, { 10.1F, 10.1F }, frost), 0u);

		for (const auto* capture : { &buffer._opaque, &buffer._alpha }) {
			for (const auto& v : capture->vertices) {
				if (v.color.x == 92u) {
					EXPECT_GE(v.position.x, 10.F - 1e-3F);
					EXPECT_LE(v.position.x, 15.F + 1e-3F);
					EXPECT_GE(v.position.y, 10.F - 1e-3F);
					EXPECT_LE(v.position.y, 30.F + 1e-3F);
				}
			}
		}
	}

	TEST(PaintRender, NoRingOrBarByDefault) {
		const auto buffer = render({ 10.F, 10.F }, { 40.F, 20.F }, style(green(), {}, 0.F));
		EXPECT_EQ(coverCount(buffer, { 30.F, 20.F }, green()), 1u);

		for (const auto* capture : { &buffer._opaque, &buffer._alpha }) {
			for (const auto& v : capture->vertices) {
				EXPECT_EQ(v.color.x, 0u);
				EXPECT_EQ(v.color.y, 255u);
				EXPECT_EQ(v.color.z, 0u);
			}
		}
	}

	namespace {
		u32 coverCount(ref<const ReflowCommandBuffer> buffer_, const math::vec2 point_, ref<const engine::color> color_) {
			// Nudge the probe off exact quad diagonals and seams, which no triangle strictly contains.
			const auto p = math::vec2 { point_.x + 1e-3F, point_.y + 7e-4F };
			const auto channel = [](const f32 v_) { return static_cast<u8>(std::lround(v_)); };
			const auto cross = [](const math::vec2 a_, const math::vec2 b_, const math::vec2 p_) {
				return (b_.x - a_.x) * (p_.y - a_.y) - (b_.y - a_.y) * (p_.x - a_.x);
			};

			auto count = 0u;
			for (const auto* capture : { &buffer_._opaque, &buffer_._alpha }) {
				for (auto i = 0uz; i + 2uz < capture->indices.size(); i += 3uz) {
					const auto& v0 = capture->vertices[capture->indices[i]];
					const auto& v1 = capture->vertices[capture->indices[i + 1uz]];
					const auto& v2 = capture->vertices[capture->indices[i + 2uz]];

					if (v0.color.x != channel(color_.r) || v0.color.y != channel(color_.g) || v0.color.z != channel(color_.b) ||
						v0.color.w != channel(color_.a)) {
						continue;
					}

					const auto a = cross(v0.position, v1.position, p);
					const auto b = cross(v1.position, v2.position, p);
					const auto c = cross(v2.position, v0.position, p);
					if ((a > 0.F && b > 0.F && c > 0.F) || (a < 0.F && b < 0.F && c < 0.F)) {
						++count;
					}
				}
			}

			return count;
		}

		sptr<uikit::Paint> placedPaint(const math::vec2 offset_, const math::vec2 size_, ref<const PaintStyleAttributes> style_) {
			auto paint = make_sptr<uikit::Paint>();
			paint->getLayoutState().layoutOffset = offset_;
			paint->getLayoutState().layoutSize = size_;
			theming::StyleRule<PaintStyleAttributes>::full(style_).applyTo(paint->getStyleAttributes());
			return paint;
		}

		ReflowCommandBuffer render(const math::vec2 offset_, const math::vec2 size_, ref<const PaintStyleAttributes> style_) {
			auto buffer = ReflowCommandBuffer {};
			placedPaint(offset_, size_, style_)->render(&buffer);
			return buffer;
		}

		engine::color red() {
			return engine::color { 255.F, 0.F, 0.F, 255.F };
		}

		engine::color green() {
			return engine::color { 0.F, 255.F, 0.F, 255.F };
		}

		PaintStyleAttributes style(ref<const engine::color> tint_, const math::fvec4 radius_, const f32 width_) {
			return PaintStyleAttributes {
				tint_, radius_, red(), width_, engine::color { 0.F, 0.F, 0.F, 0.F }, 0.F, engine::color { 0.F, 0.F, 0.F, 0.F }, 0.F
			};
		}

		PaintStyleAttributes ornamented(
			const math::fvec4 radius_,
			ref<const engine::color> ring_,
			const f32 ringWidth_,
			ref<const engine::color> bar_,
			const f32 barWidth_
		) {
			return PaintStyleAttributes {
				green(), radius_, red(), 0.F, ring_, ringWidth_, bar_, barWidth_
			};
		}
	}
}
