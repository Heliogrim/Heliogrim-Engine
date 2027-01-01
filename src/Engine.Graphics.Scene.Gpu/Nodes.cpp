module Engine.Graphics.Scene.Gpu;

import Engine.Common;
import glm;
import std;

import :Nodes;
import :Records;

using namespace hg::engine::graphics::scene;
using namespace hg;

namespace {
	constexpr auto laneCount = 8uz;

	using Lanes = std::array<f32, laneCount>;
	// 1 for a visible box, else 0.
	using LaneMask = std::array<u32, laneCount>;

	/** Eight boxes side by side, so the compiler tests them at once. */
	struct alignas(32) BoxLanes {
		std::array<Lanes, 3> centre;
		std::array<Lanes, 3> half;
		// `half` widened by the rounding error of the box
		std::array<Lanes, 3> reach;
		// rounding error over all axes
		Lanes slack;
		LaneMask filled;
	};

	// Covers the f32 rounding here and in the instance test of the GPU, relative to the largest magnitudes.
	constexpr auto margin = 16.F * std::numeric_limits<f32>::epsilon();

	/** Takes at most `laneCount` nodes, the other lanes are never visible. */
	[[nodiscard]] BoxLanes lanesOf(const std::span<const StaticNode> nodes_);

	/** Never stricter than the instance test of the GPU: the same plane and sphere tests, widened by `margin`. */
	[[nodiscard]] LaneMask visibleLanes(ref<const ViewRecord> view_, ref<const BoxLanes> boxes_);

	/**
	 * Calls `add_(view index, node, visible)` for all static nodes.
	 * Multiply by `visible`, which is 1 or 0: a branch per node is slower.
	 */
	void forEachVisible(const std::span<const ViewRecord> views_, ref<const NodeList> nodes_, auto&& add_);

	[[nodiscard]] bool contains(ref<const BlockBounds> bounds_, ref<const InstanceBlock> block_);
}

Vector<u32> hg::engine::graphics::scene::instanceLimits(
	const std::span<const ViewRecord> views_,
	ref<const NodeList> nodes_
) {
	auto out = Vector<u32>(views_.size(), nodes_.unbounded);
	forEachVisible(
		views_,
		nodes_,
		[&](const size_t view_, ref<const StaticNode> node_, const u32 visible_) {
			out[view_] += node_.count * visible_;
		}
	);
	return out;
}

Vector<DrawCounts> hg::engine::graphics::scene::drawLimits(
	const std::span<const ViewRecord> views_,
	ref<const NodeList> nodes_
) {
	auto out = Vector<DrawCounts>(views_.size(), nodes_.unboundedDraws);
	forEachVisible(
		views_,
		nodes_,
		[&](const size_t view_, ref<const StaticNode> node_, const u32 visible_) {
			out[view_] += DrawCounts { node_.draws.pairs * visible_, node_.draws.items * visible_ };
		}
	);
	return out;
}

u32 hg::engine::graphics::scene::boundViolations(ref<const NodeList> nodes_, const std::span<const InstanceBlock> blocks_) {
	auto out = 0u;
	// `blocks` goes on with the dynamic blocks, they have no bounds.
	for (const auto& [index, node] : std::views::zip(nodes_.blocks, nodes_.statics)) {
		out += index < blocks_.size() && contains(node.bounds, blocks_[index]) ? 0u : 1u;
	}
	return out;
}

/**/

namespace {
	BoxLanes lanesOf(const std::span<const StaticNode> nodes_) {
		auto out = BoxLanes {};
		for (auto i = 0uz; i < nodes_.size(); ++i) {
			const auto& low = nodes_[i].bounds.min;
			const auto& high = nodes_[i].bounds.max;
			for (auto axis = 0uz; axis < 3uz; ++axis) {
				const auto error = std::max(std::abs(low[axis]), std::abs(high[axis])) * margin;
				out.centre[axis][i] = (low[axis] + high[axis]) * .5F;
				out.half[axis][i] = (high[axis] - low[axis]) * .5F;
				out.reach[axis][i] = out.half[axis][i] + error;
				out.slack[i] += error;
			}

			// A box broken on one axis only is not empty.
			const auto empty = low.x > high.x && low.y > high.y && low.z > high.z;
			out.filled[i] = empty ? 0u : 1u;
		}
		return out;
	}

	LaneMask visibleLanes(ref<const ViewRecord> view_, ref<const BoxLanes> boxes_) {
		const auto eye = math::fvec3 { view_.current.cameraOffset };
		const auto away = math::fvec3 { std::abs(eye.x), std::abs(eye.y), std::abs(eye.z) };
		const auto& [reachX, reachY, reachZ] = boxes_.reach;
		auto x = Lanes {};
		auto y = Lanes {};
		auto z = Lanes {};
		for (auto i = 0uz; i < laneCount; ++i) {
			x[i] = boxes_.centre[0][i] - eye.x;
			y[i] = boxes_.centre[1][i] - eye.y;
			z[i] = boxes_.centre[2][i] - eye.z;
		}

		// An early exit per box costs more in wrong branch predictions than the planes it saves.
		// Comparisons with NaN are false, so a box without finite centre passes.
		auto visible = boxes_.filled;
		for (const auto plane : view_.frustum) {
			const auto normal = math::fvec3 { std::abs(plane.x), std::abs(plane.y), std::abs(plane.z) };
			const auto error = (normal.x * away.x + normal.y * away.y + normal.z * away.z + std::abs(plane.w)) * margin;
			auto any = 0u;
			for (auto i = 0uz; i < laneCount; ++i) {
				const auto distance = plane.x * x[i] + plane.y * y[i] + plane.z * z[i] + (plane.w + error);
				const auto radius = normal.x * reachX[i] + normal.y * reachY[i] + normal.z * reachZ[i];
				visible[i] = distance + radius < 0.F ? 0u : visible[i];
				any |= visible[i];
			}
			if (any == 0u) {
				return visible;
			}
		}

		const auto sphere = view_.sphere;
		const auto widened = sphere.w + (away.x + away.y + away.z + sphere.w) * margin;
		for (auto i = 0uz; i < laneCount; ++i) {
			const auto dx = std::max(std::abs(x[i] - sphere.x) - boxes_.half[0][i], 0.F);
			const auto dy = std::max(std::abs(y[i] - sphere.y) - boxes_.half[1][i], 0.F);
			const auto dz = std::max(std::abs(z[i] - sphere.z) - boxes_.half[2][i], 0.F);
			const auto radius = widened + boxes_.slack[i];
			visible[i] = dx * dx + dy * dy + dz * dz > radius * radius ? 0u : visible[i];
		}
		return visible;
	}

	void forEachVisible(const std::span<const ViewRecord> views_, ref<const NodeList> nodes_, auto&& add_) {
		const auto statics = std::span { nodes_.statics };
		for (auto first = 0uz; first < statics.size(); first += laneCount) {
			const auto nodes = statics.subspan(first, std::min(laneCount, statics.size() - first));
			const auto boxes = lanesOf(nodes);
			for (auto view = 0uz; view < views_.size(); ++view) {
				const auto visible = visibleLanes(views_[view], boxes);
				for (auto i = 0uz; i < nodes.size(); ++i) {
					add_(view, nodes[i], visible[i]);
				}
			}
		}
	}

	bool contains(ref<const BlockBounds> bounds_, ref<const InstanceBlock> block_) {
		for (auto axis = 0; axis < 3; ++axis) {
			if (not (bounds_.min[axis] <= block_.min[axis] && bounds_.max[axis] >= block_.max[axis])) {
				return false;
			}
		}
		return true;
	}
}
