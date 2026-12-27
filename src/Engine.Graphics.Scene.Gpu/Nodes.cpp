module Engine.Graphics.Scene.Gpu;

import Engine.Common;
import glm;
import std;

import :Nodes;
import :Records;

using namespace hg::engine::graphics::scene;
using namespace hg;

namespace {
	/** Never stricter than the instance test of the GPU: the same plane and sphere tests, widened by the f32 rounding of both. */
	[[nodiscard]] bool canSee(ref<const ViewRecord> view_, ref<const BlockBounds> bounds_);

	[[nodiscard]] bool contains(ref<const BlockBounds> bounds_, ref<const InstanceBlock> block_);
}

u32 hg::engine::graphics::scene::instanceLimit(ref<const ViewRecord> view_, ref<const NodeList> nodes_) {
	auto out = nodes_.unbounded;
	for (const auto& node : nodes_.statics) {
		out += canSee(view_, node.bounds) ? node.count : 0u;
	}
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
	bool canSee(ref<const ViewRecord> view_, ref<const BlockBounds> bounds_) {
		constexpr auto margin = 16.F * std::numeric_limits<f32>::epsilon();
		const auto& low = bounds_.min;
		const auto& high = bounds_.max;
		const auto& eye = view_.current.cameraOffset;
		// A box broken on one axis only is not empty.
		if (low.x > high.x && low.y > high.y && low.z > high.z) {
			return false;
		}

		const auto centre = math::fvec3 {
			(low.x + high.x) * .5F - eye.x, (low.y + high.y) * .5F - eye.y, (low.z + high.z) * .5F - eye.z
		};
		const auto half = math::fvec3 { (high.x - low.x) * .5F, (high.y - low.y) * .5F, (high.z - low.z) * .5F };
		// Largest magnitude in the subtraction of the camera, it decides the rounding error.
		const auto reach = math::fvec3 {
			std::max(std::abs(low.x), std::abs(high.x)) + std::abs(eye.x),
			std::max(std::abs(low.y), std::abs(high.y)) + std::abs(eye.y),
			std::max(std::abs(low.z), std::abs(high.z)) + std::abs(eye.z)
		};

		for (const auto& plane : view_.frustum) {
			const auto x = std::abs(plane.x);
			const auto y = std::abs(plane.y);
			const auto z = std::abs(plane.z);
			const auto distance = plane.x * centre.x + plane.y * centre.y + plane.z * centre.z + plane.w;
			const auto radius = x * half.x + y * half.y + z * half.z;
			const auto error = (x * reach.x + y * reach.y + z * reach.z + std::abs(plane.w)) * margin;
			if (distance + radius + error < 0.F) {
				return false;
			}
		}

		const auto& sphere = view_.sphere;
		const auto dx = std::max(std::abs(centre.x - sphere.x) - half.x, 0.F);
		const auto dy = std::max(std::abs(centre.y - sphere.y) - half.y, 0.F);
		const auto dz = std::max(std::abs(centre.z - sphere.z) - half.z, 0.F);
		const auto radius = sphere.w + (reach.x + reach.y + reach.z + sphere.w) * margin;
		// A box without finite centre passes.
		return not (dx * dx + dy * dy + dz * dz > radius * radius);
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
