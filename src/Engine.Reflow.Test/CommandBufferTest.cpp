#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	void addH(ref<Font> font_);
}

namespace ReflowModule {
	static void drawQuads(ref<ReflowCommandBuffer> buffer_, const u32 count_) {
		for (u32 i = 0uL; i < count_; ++i) {
			const auto o = static_cast<float>(i);
			buffer_.drawQuad({ o, 0.F }, { o + 1.F, 0.F }, { o + 1.F, 1.F }, { o, 1.F }, hg::engine::color { 255.F, 0.F, 0.F, 128.F });
		}
	}

	TEST(ReflowCommandBuffer, ResetKeepsCapacityAndZeroesLayer) {
		ReflowCommandBuffer buffer {};
		buffer.pushLayer(3u);
		drawQuads(buffer, 100uL);

		const auto capacity = buffer._alpha.vertices.capacity();
		const void* const data = buffer._alpha.vertices.data();
		ASSERT_GT(capacity, 0uz);

		buffer.reset();

		EXPECT_EQ(buffer._alpha.vertices.size(), 0uz);
		EXPECT_EQ(buffer._alpha.vertices.capacity(), capacity);
		EXPECT_EQ(buffer.getCurrentMaxLayer(), 0u);

		// the current layer reads through the next vertex, there is no accessor
		drawQuads(buffer, 100uL);
		EXPECT_EQ(buffer._alpha.vertices[0].layer, 0u);
		EXPECT_EQ(buffer._alpha.vertices.data(), data);
	}

	TEST(ReflowCommandBuffer, QuadsGrowGeometrically) {
		ReflowCommandBuffer buffer {};
		Vector<const void*> seen {};

		for (u32 i = 0uL; i < 4096uL; ++i) {
			drawQuads(buffer, 1uL);
			if (seen.empty() || seen.back() != buffer._alpha.vertices.data()) {
				seen.push_back(buffer._alpha.vertices.data());
			}
		}

		EXPECT_LE(seen.size(), 32uz);
	}

	TEST(ReflowCommandBuffer, RectLineCoversTheEdgeInsideTheRect) {
		auto buffer = ReflowCommandBuffer {};
		buffer.drawRectLine({ 10.F, 20.F }, { 20.F, 26.F }, hg::engine::color { 255.F, 0.F, 0.F, 128.F }, 2.F);

		const auto& capture = buffer._alpha;
		auto area = 0.F;
		for (auto i = 0uz; i + 2uz < capture.indices.size(); i += 3uz) {
			const auto a = capture.vertices[capture.indices[i]].position;
			const auto b = capture.vertices[capture.indices[i + 1uz]].position;
			const auto c = capture.vertices[capture.indices[i + 2uz]].position;
			area += std::abs((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) * 0.5F;
		}
		EXPECT_FLOAT_EQ(area, 10.F * 6.F - 6.F * 2.F);

		for (const auto& vertex : capture.vertices) {
			const auto x = vertex.position.x;
			const auto y = vertex.position.y;
			EXPECT_TRUE(x >= 10.F && x <= 20.F && y >= 20.F && y <= 26.F) << x << ", " << y;
			EXPECT_FALSE(x > 12.F && x < 18.F && y > 22.F && y < 24.F) << x << ", " << y;
		}
	}

	TEST(ReflowCommandBuffer, TextAroundAQuadKeepsTheQuadOutOfTheTextSpans) {
		Font font {};
		font._sizes.push_back(16uL);
		const auto key = font.encodeKey(static_cast<GlyphCode>('a'), 16uL);
		font._glyphs.insert({ key, new FontGlyph { { 4uL, 4uL }, { 0, 0 }, 4.F, { 0.F, 0.F }, { 1.F, 1.F } } });

		ReflowCommandBuffer buffer {};
		const auto white = hg::engine::color { 255.F, 255.F, 255.F, 128.F };
		buffer.drawText({ 0.F, 0.F }, "a", font, 16.F, white);
		drawQuads(buffer, 1uL);
		buffer.drawText({ 0.F, 0.F }, "a", font, 16.F, white);

		const auto& spans = buffer._alpha.imageSpan;
		ASSERT_EQ(spans.size(), 2uz);
		EXPECT_EQ(spans[0].first, 0u);
		EXPECT_EQ(spans[0].last, 6u);
		EXPECT_EQ(spans[1].first, 12u);
		EXPECT_EQ(spans[1].last, 18u);
		EXPECT_EQ(spans[0].idx, 0u);
		EXPECT_EQ(spans[1].idx, 0u);
		EXPECT_EQ(buffer._images.size(), 1uz);
	}

	TEST(ReflowCommandBuffer, AdjacentTextOnOneAtlasMergesIntoOneSpan) {
		Font font {};
		font._sizes.push_back(16uL);
		const auto key = font.encodeKey(static_cast<GlyphCode>('a'), 16uL);
		font._glyphs.insert({ key, new FontGlyph { { 4uL, 4uL }, { 0, 0 }, 4.F, { 0.F, 0.F }, { 1.F, 1.F } } });

		ReflowCommandBuffer buffer {};
		const auto white = hg::engine::color { 255.F, 255.F, 255.F, 128.F };
		buffer.drawText({ 0.F, 0.F }, "a", font, 16.F, white);
		buffer.drawText({ 0.F, 0.F }, "a", font, 16.F, white);

		const auto& spans = buffer._alpha.imageSpan;
		ASSERT_EQ(spans.size(), 1uz);
		EXPECT_EQ(spans[0].first, 0u);
		EXPECT_EQ(spans[0].last, 12u);
		EXPECT_EQ(buffer._images.size(), 1uz);
	}

	TEST(ReflowCommandBuffer, OpaqueAfterAlphaKeepsPaintOrder) {
		ReflowCommandBuffer buffer {};
		const auto opaque = hg::engine::color { 0.F, 0.F, 255.F, 255.F };
		buffer.drawRect({ 0.F, 0.F }, { 4.F, 4.F }, opaque);
		drawQuads(buffer, 1uL);
		// a popup background painted over translucent content must not move into the earlier opaque pass
		buffer.drawRect({ 0.F, 0.F }, { 4.F, 4.F }, opaque);

		EXPECT_EQ(buffer._opaque.indices.size(), 6uz);
		ASSERT_EQ(buffer._alpha.indices.size(), 12uz);
		EXPECT_EQ(buffer._alpha.vertices[4].color.a, 255u);
	}

	TEST(ReflowCommandBuffer, GradientKeepsItsCorners) {
		ReflowCommandBuffer buffer {};
		const auto colors = Array<hg::engine::color, 4> {
			hg::engine::color { 255.F, 0.F, 0.F, 255.F },
			hg::engine::color { 0.F, 255.F, 0.F, 255.F },
			hg::engine::color { 0.F, 0.F, 255.F, 255.F },
			hg::engine::color { 10.F, 20.F, 30.F, 255.F }
		};
		buffer.drawQuad({ 0.F, 0.F }, { 4.F, 0.F }, { 4.F, 2.F }, { 0.F, 2.F }, colors);

		ASSERT_EQ(buffer._opaque.vertices.size(), 4uz);
		EXPECT_EQ(buffer._opaque.indices.size(), 6uz);
		EXPECT_TRUE(buffer._alpha.vertices.empty());

		constexpr float corners[4][2] { { 0.F, 0.F }, { 4.F, 0.F }, { 4.F, 2.F }, { 0.F, 2.F } };
		for (auto i = 0uz; i < 4uz; ++i) {
			const auto& vertex = buffer._opaque.vertices[i];
			EXPECT_EQ(vertex.position.x, corners[i][0]) << i;
			EXPECT_EQ(vertex.position.y, corners[i][1]) << i;
			EXPECT_EQ(vertex.color.r, static_cast<u8>(colors[i].r)) << i;
			EXPECT_EQ(vertex.color.g, static_cast<u8>(colors[i].g)) << i;
			EXPECT_EQ(vertex.color.b, static_cast<u8>(colors[i].b)) << i;
			EXPECT_EQ(vertex.color.a, 255u) << i;
		}
	}

	TEST(ReflowCommandBuffer, GradientWithOneAlphaIsAlpha) {
		ReflowCommandBuffer buffer {};
		const auto solid = hg::engine::color { 0.F, 0.F, 255.F, 255.F };
		const auto faded = hg::engine::color { 0.F, 0.F, 255.F, 254.F };
		buffer.drawQuad({ 0.F, 0.F }, { 4.F, 0.F }, { 4.F, 2.F }, { 0.F, 2.F }, { solid, solid, faded, solid });

		EXPECT_TRUE(buffer._opaque.vertices.empty());
		EXPECT_EQ(buffer._alpha.indices.size(), 6uz);
	}

	TEST(ReflowCommandBuffer, GradientWithoutAlphaIsDropped) {
		ReflowCommandBuffer buffer {};
		const auto none = hg::engine::color { 255.F, 255.F, 255.F, 0.F };
		const auto faint = hg::engine::color { 255.F, 255.F, 255.F, 1.F };
		// one visible corner keeps the quad
		buffer.drawQuad({ 0.F, 0.F }, { 4.F, 0.F }, { 4.F, 2.F }, { 0.F, 2.F }, { none, none, faint, none });
		ASSERT_EQ(buffer._alpha.vertices.size(), 4uz);

		buffer.drawQuad({ 0.F, 0.F }, { 4.F, 0.F }, { 4.F, 2.F }, { 0.F, 2.F }, { none, none, none, none });
		EXPECT_EQ(buffer._alpha.vertices.size(), 4uz);
		EXPECT_TRUE(buffer._opaque.vertices.empty());
	}

	TEST(ReflowCommandBuffer, DrawTextHangsGlyphFromBaseline) {
		Font font {};
		addH(font);

		ReflowCommandBuffer buffer {};
		buffer.drawText({ 0.F, 11.F }, "H", font, 13.F, hg::engine::color { 255.F, 255.F, 255.F, 255.F });

		ASSERT_EQ(buffer._alpha.vertices.size(), 4uz);
		EXPECT_FLOAT_EQ(buffer._alpha.vertices[0].position.y, 11.F - 8.F * 13.F / 12.F);
		EXPECT_FLOAT_EQ(buffer._alpha.vertices[2].position.y, 11.F);
	}

	TEST(ReflowCommandBuffer, DrawTextSnapsBaselineToPixel) {
		Font font {};
		addH(font);

		ReflowCommandBuffer buffer {};
		const auto white = hg::engine::color { 255.F, 255.F, 255.F, 255.F };
		buffer.drawText({ 0.F, 10.5F }, "H", font, 13.F, white);
		buffer.drawText({ 0.F, 10.4F }, "H", font, 13.F, white);

		ASSERT_EQ(buffer._alpha.vertices.size(), 8uz);
		EXPECT_FLOAT_EQ(buffer._alpha.vertices[2].position.y, 11.F);
		EXPECT_FLOAT_EQ(buffer._alpha.vertices[6].position.y, 10.F);
	}
}

/**/

namespace {
	void addH(ref<Font> font_) {
		font_._sizes.push_back(12uL);
		const auto key = font_.encodeKey(static_cast<GlyphCode>('H'), 12uL);
		font_._glyphs.insert({ key, new FontGlyph { { 6uL, 8uL }, { 0, 8 }, 6.F, { 0.F, 0.F }, { 1.F, 1.F } } });
	}
}
