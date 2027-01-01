#include "GradientPaint.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "ArcSegments.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Graphics;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	/** A cut across the axis: where it lies along it and how far the box is inset on both sides there. */
	struct Cut {
		f32 at;
		f32 inset;
	};

	[[nodiscard]] Cut cornerCut(const u32 index_, const u32 segments_, const f32 radius_, const f32 length_) noexcept;

	[[nodiscard]] engine::color colorAt(ref<const Vector<engine::color>> stops_, const f32 fraction_) noexcept;
}

GradientPaint::GradientPaint(const ReflowAxis axis_) :
	InheritMeta(),
	_axis(axis_),
	_stops() {}

GradientPaint::~GradientPaint() = default;

void GradientPaint::setStops(Vector<engine::color> stops_) {
	::hg::assertrt(stops_.size() >= 2uz);

	if (std::ranges::equal(_stops, stops_)) {
		return;
	}

	_stops = ::hg::move(stops_);
	markPaintPending();
}

string GradientPaint::getTag() const noexcept {
	return std::format(R"(GradientPaint <{:#x}>)", reinterpret_cast<u64>(this));
}

void GradientPaint::render(const ptr<ReflowCommandBuffer> cmd_) {

	const auto padding = getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
	const auto offset = _layoutState.layoutOffset + math::vec2 { padding.x, padding.y };
	const auto size = _layoutState.layoutSize - math::vec2 { padding.x + padding.z, padding.y + padding.w };

	// Negated comparisons reject NaN, which would never advance the walk below.
	if (not (size.x > 0.F && size.y > 0.F) || _stops.size() < 2uz) {
		return;
	}

	/**/

	const auto horizontal = _axis == ReflowAxis::eXAxis;
	const auto length = horizontal ? size.x : size.y;
	const auto cross = horizontal ? size.y : size.x;
	// max with zero first also turns a NaN radius into zero.
	const auto radius = std::max(
		0.F, std::min(getStyleAttributes().valueOf<attr::PaintStyle::borderRadius>().x, std::min(size.x, size.y) * 0.5F)
	);

	const auto segments = arcSegments(radius, 0.5F * math::pi);
	const auto corners = 2u * (segments + 1u);
	const auto lastStop = static_cast<u32>(_stops.size() - 1uz);

	const auto opacity = getStyleAttributes().valueOf<attr::PaintStyle::tint>().a / 255.F;
	const auto faded = [&](const f32 fraction_) {
		auto result = colorAt(_stops, fraction_);
		result.a = std::round(result.a * opacity);
		return result;
	};

	// Closer cuts are one cut.
	constexpr auto epsilon = 1e-3F;

	// Merges the corner points of the outline with the stops, both ascending along the axis.
	auto corner = 1u;
	auto stop = 1u;
	auto before = cornerCut(0u, segments, radius, length);
	auto from = before;
	auto fromColor = faded(0.F);
	auto point = cornerCut(corner, segments, radius, length);

	while (corner < corners) {
		const auto stopAt = stop < lastStop ? length * static_cast<f32>(stop) / static_cast<f32>(lastStop) : length;
		const auto at = std::min(point.at, stopAt);

		if (at - from.at > epsilon) {
			// A stop between two corner points lies on their chord, so the stops never change the outline.
			const auto chord = point.at - before.at;
			const auto part = chord > epsilon ? (at - before.at) / chord : 1.F;
			const auto to = Cut { at, before.inset + (point.inset - before.inset) * part };
			const auto toColor = faded(at / length);

			const auto vertex = [&](const f32 along_, const f32 across_) {
				return offset + (horizontal ? math::vec2 { along_, across_ } : math::vec2 { across_, along_ });
			};
			const auto nearFrom = vertex(from.at, from.inset);
			const auto farFrom = vertex(from.at, cross - from.inset);
			const auto nearTo = vertex(to.at, to.inset);
			const auto farTo = vertex(to.at, cross - to.inset);

			// Both axes keep the winding of drawRect.
			if (horizontal) {
				cmd_->drawQuad(nearFrom, nearTo, farTo, farFrom, { fromColor, toColor, toColor, fromColor });

			} else {
				cmd_->drawQuad(nearFrom, farFrom, farTo, nearTo, { fromColor, fromColor, toColor, toColor });
			}

			from = to;
			fromColor = toColor;
		}

		if (point.at <= at + epsilon) {
			before = point;
			if (++corner < corners) {
				point = cornerCut(corner, segments, radius, length);
			}
		}

		if (stop < lastStop && stopAt <= at + epsilon) {
			++stop;
		}
	}
}

sptr<uikit::GradientPaint> uikit::makeGradientPaint(const StringView component_, const ReflowAxis axis_) {
	auto paint = make_sptr<GradientPaint>(axis_);
	paint->component = String { component_ };
	paint->inheritStates = true;
	return paint;
}

/**/

namespace {
	Cut cornerCut(const u32 index_, const u32 segments_, const f32 radius_, const f32 length_) noexcept {
		// The second half mirrors the first. Equal angles give both axes the same points.
		const auto far = index_ > segments_;
		const auto step = far ? 2u * segments_ + 1u - index_ : index_;
		const auto theta = 0.5F * math::pi * static_cast<f32>(step) / static_cast<f32>(segments_);
		const auto at = radius_ * (1.F - math::cosf(theta));

		return { far ? length_ - at : at, radius_ * (1.F - math::sinf(theta)) };
	}

	engine::color colorAt(ref<const Vector<engine::color>> stops_, const f32 fraction_) noexcept {
		const auto scaled = fraction_ * static_cast<f32>(stops_.size() - 1uz);
		const auto index = std::min(static_cast<size_t>(scaled), stops_.size() - 2uz);
		const auto part = scaled - static_cast<f32>(index);
		const auto& lhs = stops_[index];
		const auto& rhs = stops_[index + 1uz];

		const auto mix = [part](const f32 from_, const f32 to_) {
			return std::clamp(std::round(from_ + (to_ - from_) * part), 0.F, 255.F);
		};
		return engine::color { mix(lhs.r, rhs.r), mix(lhs.g, rhs.g), mix(lhs.b, rhs.b), mix(lhs.a, rhs.a) };
	}
}
