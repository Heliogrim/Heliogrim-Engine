module Engine.Graphics.Scene.Gpu;

import Engine.Common;
import Engine.Graphics;
import std;

using namespace hg::engine::graphics::scene;
using namespace hg;

namespace {
	/** Equal length of orthogonal columns; false for a zero or non-finite scale. */
	[[nodiscard]] bool hasUniformScale(ref<const math::fvec3> x_, ref<const math::fvec3> y_, ref<const math::fvec3> z_) noexcept;
}

CellOffset hg::engine::graphics::scene::splitTranslation(ref<const math::fvec3> translation_) noexcept {
	return { .cell = {}, .offset = translation_ };
}

void hg::engine::graphics::scene::writeInstance(ref<GpuSceneTables> tables_, const InstanceId id_, ref<const InstanceWrite> write_) {
	const auto& world = write_.world;
	const auto x = math::fvec3 { world[0] };
	const auto y = math::fvec3 { world[1] };
	const auto z = math::fvec3 { world[2] };
	const auto split = splitTranslation(math::fvec3 { world[3] });

	auto flags = write_.flags;
	flags &= ~(static_cast<u32>(InstanceFlag::eMirrored) | static_cast<u32>(InstanceFlag::eUniformScale));
	if (x.crossed(y).dot(z) < 0.F) {
		flags |= static_cast<u32>(InstanceFlag::eMirrored);
	}
	if (hasUniformScale(x, y, z)) {
		flags |= static_cast<u32>(InstanceFlag::eUniformScale);
	}

	// The records hold rows, the matrix holds columns.
	const auto transform = InstanceTransform {
		.row0 = { x.x, y.x, z.x, split.offset.x },
		.row1 = { x.y, y.y, z.y, split.offset.y },
		.row2 = { x.z, y.z, z.z, split.offset.z },
		.cell = split.cell
	};

	const auto refs = InstanceRefs {
		.geometry = write_.geometry,
		.materialBase = write_.materialBase,
		.flags = flags,
		.layerMask = write_.layerMask
	};

	tables_.write(
			id_,
			transform,
			refs,
			write_.teleported ? InstanceMotion::eDiscontinuous : InstanceMotion::eContinuous
		);
}

void hg::engine::graphics::scene::removeInstance(ref<GpuSceneTables> tables_, const InstanceId id_) {
	// Freeing clears the refs, so `visible` too, and lowers the block count.
	tables_.free(id_);
}

/**/

namespace {
	bool hasUniformScale(ref<const math::fvec3> x_, ref<const math::fvec3> y_, ref<const math::fvec3> z_) noexcept {
		const auto x = x_.dot(x_);
		const auto y = y_.dot(y_);
		const auto z = z_.dot(z_);
		if (not std::isfinite(x + y + z) || x <= 0.F) {
			return false;
		}

		const auto tolerance = 1e-4F * std::max({ x, y, z });
		return std::abs(x - y) <= tolerance && std::abs(x - z) <= tolerance &&
			std::abs(x_.dot(y_)) <= tolerance &&
			std::abs(x_.dot(z_)) <= tolerance &&
			std::abs(y_.dot(z_)) <= tolerance;
	}
}
