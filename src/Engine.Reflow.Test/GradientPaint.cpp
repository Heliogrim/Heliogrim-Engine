#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr auto offset = math::vec2 { 10.F, 20.F };

		[[nodiscard]] sptr<uikit::GradientPaint> placedGradient(const math::vec2 size_, const ReflowAxis axis_, const u32 stops_);

		[[nodiscard]] ReflowCommandBuffer render(ref<const sptr<uikit::GradientPaint>> paint_);

		[[nodiscard]] u32 coverCount(ref<const decltype(ReflowCommandBuffer::_opaque)> capture_, const math::vec2 point_);

		[[nodiscard]] engine::color black();

		[[nodiscard]] engine::color white();
	}

	TEST(GradientPaint, SlicesDoNotOverlap) {
		struct Case {
			math::vec2 size;
			u32 stops;
			size_t quads;
		};

		constexpr Case cases[] {
			{ { 226.F, 140.F }, 2u, 9uz },
			{ { 226.F, 12.F }, 7u, 14uz },
			{ { 226.F, 12.F }, 33u, 40uz },
			// As long as both corners: they share the middle cut.
			{ { 12.F, 40.F }, 2u, 8uz }
		};

		for (const auto& [size, stops, quads] : cases) {
			const auto buffer = render(placedGradient(size, ReflowAxis::eXAxis, stops));
			const auto& vertices = buffer._opaque.vertices;
			ASSERT_EQ(vertices.size(), quads * 4uz);

			EXPECT_FLOAT_EQ(vertices.front().position.x, offset.x);
			EXPECT_FLOAT_EQ(vertices[vertices.size() - 3uz].position.x, offset.x + size.x);

			for (auto first = 4uz; first < vertices.size(); first += 4uz) {
				// The cut a slice starts with is the one the slice before ends with.
				EXPECT_EQ(vertices[first].position.x, vertices[first - 3uz].position.x);
				EXPECT_EQ(vertices[first].position.y, vertices[first - 3uz].position.y);
				EXPECT_EQ(vertices[first + 3uz].position.y, vertices[first - 2uz].position.y);
				EXPECT_GT(vertices[first + 1uz].position.x, vertices[first].position.x);
			}
		}
	}

	TEST(GradientPaint, ColoursFollowTheStops) {
		// Corner points end at a quarter of the width, the middle stop is in the middle.
		const auto paint = placedGradient({ 24.F, 24.F }, ReflowAxis::eXAxis, 2u);
		paint->setStops({ black(), white(), black() });
		const auto buffer = render(paint);

		auto quarter = 0u;
		auto middle = 0u;
		for (const auto& vertex : buffer._opaque.vertices) {
			if (vertex.position.x == offset.x + 6.F) {
				EXPECT_EQ(vertex.color.x, 128u);
				++quarter;

			} else if (vertex.position.x == offset.x + 12.F) {
				EXPECT_EQ(vertex.color.x, 255u);
				++middle;
			}
		}
		EXPECT_GT(quarter, 0u);
		EXPECT_GT(middle, 0u);

		/* The same stops again mark nothing. */

		static_cast<void>(paint->clearRenderPending());
		paint->setStops({ black(), white(), black() });
		EXPECT_FALSE(paint->clearRenderPending());

		paint->setStops({ white(), black() });
		EXPECT_TRUE(paint->clearRenderPending());
	}

	TEST(GradientPaint, BothAxesShareTheOutline) {
		// 9 stops cut inside the corners.
		for (const auto stops : { 2u, 9u }) {
			const auto horizontal = render(placedGradient({ 24.F, 16.F }, ReflowAxis::eXAxis, stops));
			const auto vertical = render(placedGradient({ 24.F, 16.F }, ReflowAxis::eYAxis, 2u));

			auto covered = 0u;
			for (auto y = offset.y; y < offset.y + 16.F; y += 0.125F) {
				for (auto x = offset.x; x < offset.x + 24.F; x += 0.125F) {
					// Off the seams and diagonals, which no triangle strictly contains.
					const auto point = math::vec2 { x + 0.0513F, y + 0.0371F };
					const auto count = coverCount(horizontal._opaque, point);
					EXPECT_LE(count, 1u) << x << "," << y;
					EXPECT_EQ(count, coverCount(vertical._opaque, point)) << x << "," << y;
					covered += count;
				}
			}
			EXPECT_GT(covered, 0u);
		}
	}

	TEST(GradientPaint, TranslucentStopsBlendOverAnOpaquePaint) {
		const auto clear = engine::color { 0.F, 0.F, 0.F, 0.F };
		const auto alongX = placedGradient({ 24.F, 24.F }, ReflowAxis::eXAxis, 2u);
		alongX->setStops({ clear, black(), black() });
		const auto alone = render(alongX);

		// The opaque second half follows into the alpha capture, which keeps the paint order.
		EXPECT_TRUE(alone._opaque.vertices.empty());
		ASSERT_FALSE(alone._alpha.vertices.empty());
		for (const auto& vertex : alone._alpha.vertices) {
			const auto expected = std::min((vertex.position.x - offset.x) / 12.F, 1.F) * 255.F;
			EXPECT_NEAR(static_cast<f32>(vertex.color.w), expected, 0.5F) << vertex.position.x;
		}

		/* Stacked over an opaque paint. */

		const auto alongY = placedGradient({ 24.F, 24.F }, ReflowAxis::eYAxis, 2u);
		alongY->setStops({ clear, black(), black() });
		auto stacked = render(placedGradient({ 24.F, 24.F }, ReflowAxis::eXAxis, 2u));
		alongY->render(&stacked);

		ASSERT_FALSE(stacked._opaque.vertices.empty());
		ASSERT_FALSE(stacked._alpha.vertices.empty());
		for (auto y = offset.y; y < offset.y + 24.F; y += 0.25F) {
			for (auto x = offset.x; x < offset.x + 24.F; x += 0.25F) {
				const auto point = math::vec2 { x + 0.0513F, y + 0.0371F };
				EXPECT_EQ(coverCount(stacked._opaque, point), coverCount(stacked._alpha, point)) << x << "," << y;
			}
		}
	}

	TEST(GradientPaint, NotANumberEnds) {
		constexpr auto nan = std::numeric_limits<f32>::quiet_NaN();
		for (const auto size : { math::vec2 { nan, 20.F }, math::vec2 { 40.F, nan } }) {
			const auto buffer = render(placedGradient(size, ReflowAxis::eXAxis, 3u));
			EXPECT_TRUE(buffer._opaque.vertices.empty());
		}

		// A NaN radius counts as none: one slice between two stops.
		const auto paint = placedGradient({ 40.F, 20.F }, ReflowAxis::eXAxis, 2u);
		paint->getStyleAttributes().update<attr::PaintStyle::borderRadius>(math::fvec4 { nan });
		EXPECT_EQ(render(paint)._opaque.vertices.size(), 4uz);
	}

	TEST(GradientPaint, EmptyBoxDrawsNothing) {
		EXPECT_FALSE(render(placedGradient({ 40.F, 20.F }, ReflowAxis::eXAxis, 2u))._opaque.vertices.empty());

		for (const auto size : { math::vec2 { 0.F, 20.F }, math::vec2 { 40.F, 0.F }, math::vec2 { 0.F, 0.F } }) {
			const auto buffer = render(placedGradient(size, ReflowAxis::eXAxis, 2u));
			EXPECT_TRUE(buffer._opaque.vertices.empty());
			EXPECT_TRUE(buffer._alpha.vertices.empty());
		}

		/* Stops never set. */

		const auto unset = uikit::makeGradientPaint("Gradient", ReflowAxis::eXAxis);
		unset->getLayoutState().layoutSize = math::vec2 { 40.F, 20.F };
		EXPECT_TRUE(render(unset)._opaque.vertices.empty());
	}

	TEST(GradientPaint, TheAlphaOfTheTintScalesTheStops) {
		const auto paint = placedGradient({ 40.F, 20.F }, ReflowAxis::eXAxis, 2u);
		const auto full = render(paint);
		paint->getStyleAttributes().update<attr::PaintStyle::tint>(engine::color { 0.F, 0.F, 0.F, 127.5F });

		// Only the alpha, the stops keep their colours
		const auto half = render(paint);
		EXPECT_TRUE(half._opaque.vertices.empty());
		ASSERT_EQ(half._alpha.vertices.size(), full._opaque.vertices.size());
		for (auto i = 0uz; i < half._alpha.vertices.size(); ++i) {
			EXPECT_EQ(static_cast<f32>(half._alpha.vertices[i].color.w), 128.F);
			EXPECT_EQ(half._alpha.vertices[i].color.x, full._opaque.vertices[i].color.x);
		}

		paint->getStyleAttributes().update<attr::PaintStyle::tint>(engine::color { 255.F, 255.F, 255.F, 0.F });
		const auto none = render(paint);
		EXPECT_TRUE(none._opaque.vertices.empty());
		for (const auto& vertex : none._alpha.vertices) {
			EXPECT_EQ(vertex.color.w, 0u);
		}
	}

	/**/

	namespace {
		sptr<uikit::GradientPaint> placedGradient(const math::vec2 size_, const ReflowAxis axis_, const u32 stops_) {
			auto paint = uikit::makeGradientPaint("Gradient", axis_);
			paint->getLayoutState().layoutOffset = offset;
			paint->getLayoutState().layoutSize = size_;
			paint->getStyleAttributes().update<attr::PaintStyle::borderRadius>(math::fvec4 { 6.F });
			// Only a style gives the alpha, and no theme is set here
			paint->getStyleAttributes().update<attr::PaintStyle::tint>(white());

			auto stops = Vector<engine::color> {};
			for (auto i = 0u; i < stops_; ++i) {
				stops.emplace_back(i % 2u == 0u ? black() : white());
			}
			paint->setStops(::hg::move(stops));
			return paint;
		}

		ReflowCommandBuffer render(ref<const sptr<uikit::GradientPaint>> paint_) {
			auto buffer = ReflowCommandBuffer {};
			paint_->render(&buffer);
			return buffer;
		}

		u32 coverCount(ref<const decltype(ReflowCommandBuffer::_opaque)> capture_, const math::vec2 point_) {
			const auto cross = [](const math::vec2 a_, const math::vec2 b_, const math::vec2 p_) {
				return (b_.x - a_.x) * (p_.y - a_.y) - (b_.y - a_.y) * (p_.x - a_.x);
			};

			auto count = 0u;
			for (auto i = 0uz; i + 2uz < capture_.indices.size(); i += 3uz) {
				const auto& v0 = capture_.vertices[capture_.indices[i]];
				const auto& v1 = capture_.vertices[capture_.indices[i + 1uz]];
				const auto& v2 = capture_.vertices[capture_.indices[i + 2uz]];

				const auto a = cross(v0.position, v1.position, point_);
				const auto b = cross(v1.position, v2.position, point_);
				const auto c = cross(v2.position, v0.position, point_);
				if ((a > 0.F && b > 0.F && c > 0.F) || (a < 0.F && b < 0.F && c < 0.F)) {
					++count;
				}
			}
			return count;
		}

		engine::color black() {
			return engine::color { 0.F, 0.F, 0.F, 255.F };
		}

		engine::color white() {
			return engine::color { 255.F, 255.F, 255.F, 255.F };
		}
	}
}
