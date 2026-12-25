#include "../pch.h"

/**/

#include "../Harness/FunctionTier.hpp"
#include "../Harness/GpuTest.hpp"

import Engine.Graphics.Scene.Gpu;
import glm;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::graphics::scene;
using namespace hg;

namespace {
	class CameraRelative :
		public GpuTest {};

	struct Sample {
		math::ivec3 cell;
		math::fvec3 offset;
		math::ivec3 camCell;
		math::fvec3 camOffset;
	};

	constexpr auto extent = 256u;

	// One sample per texel, written the same way in `sample` below: cells to +-39000, offsets [-128,128) m and
	// camera offsets [-256,256) m in steps that f32 holds exactly. Every second sample sits next to the camera, and
	// half of those have both cells moved by 2^30, where f32 cannot tell neighbouring cells apart.
	constexpr auto fragment = R"(
@output (mode = forward, id = "color") f32vec4 color;

fn hash(v: u32) -> u32 {
	let state = v * 747796405u + 2891336453u;
	let word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	return (word >> 22u) ^ word;
}

fn wide(v: u32) -> s32 {
	return s32(hash(v) % 78001u) - 39000;
}

fn signed24(v: u32) -> f32 {
	return f32(s32(hash(v) >> 8u) - 8388608);
}

fn main() {
	let index = u32(frag_coord.y) * 256u + u32(frag_coord.x);
	let seed = index * 16u;

	let camCell = s32vec3(wide(seed), wide(seed + 1u), wide(seed + 2u));
	let cell = s32vec3(wide(seed + 3u), wide(seed + 4u), wide(seed + 5u));
	if ((index & 1u) == 0u) {
		cell = camCell + s32vec3(
			s32(hash(seed + 3u) % 9u) - 4,
			s32(hash(seed + 4u) % 9u) - 4,
			s32(hash(seed + 5u) % 9u) - 4
		);
	}
	if ((index & 3u) == 0u) {
		cell = cell + s32vec3(1073741824);
		camCell = camCell + s32vec3(1073741824);
	}

	let offset = f32vec3(signed24(seed + 6u), signed24(seed + 7u), signed24(seed + 8u)) * 0.0000152587890625;
	let camOffset = f32vec3(signed24(seed + 9u), signed24(seed + 10u), signed24(seed + 11u)) * 0.000030517578125;

	color = f32vec4(cameraRelative(cell, offset, camCell, camOffset, 256.0), 1.0);
}
)";

	[[nodiscard]] Sample sample(const u32 index_) noexcept;

	[[nodiscard]] math::fvec4 twin(const u32 x_, const u32 y_);

	// Every component within `2^-15 m + 2^-24 |r|` of the reference r in f64. The bound covers cell-local offsets
	// only: a position kept as cell 0 with a large offset, as the interim instance data does, is outside of it.
	// The bound assumes that the device rounds to nearest.
	[[nodiscard]] CheckResult withinDoubleReference(ref<const Raster> actual_, ref<const Raster> expected_);

	// Every component within `2^-15 + 2^-22 |r|` of the CPU twin: without a declared rounding mode, Vulkan lets a
	// correctly rounded result be either neighbouring float.
	[[nodiscard]] CheckResult withinTwinTolerance(ref<const Raster> actual_, ref<const Raster> expected_);

	template <typename Reference_>
	[[nodiscard]] CheckResult within(StringView name_, ref<const Raster> actual_, const f64 slope_, Reference_ reference_);

	[[nodiscard]] Report runCameraRelative(ref<const sptr<engine::graphics::Device>> device_, StringView name_, Kernel kernel_);
}

TEST_F(CameraRelative, MatchesDoubleReference) {
	const auto report = runCameraRelative(device(), "CameraRelative.MatchesDoubleReference", withinDoubleReference);
	EXPECT_TRUE(report.passed()) << report.text();
}

TEST_F(CameraRelative, MatchesCpuTwin) {
	const auto report = runCameraRelative(device(), "CameraRelative.MatchesCpuTwin", withinTwinTolerance);
	EXPECT_TRUE(report.passed()) << report.text();
}

/**/

namespace {
	Sample sample(const u32 index_) noexcept {

		const auto hash = [index_](const u32 salt_) {
			const auto state = (index_ * 16u + salt_) * 747796405u + 2891336453u;
			const auto word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
			return (word >> 22u) ^ word;
		};
		const auto wide = [&hash](const u32 salt_) { return static_cast<s32>(hash(salt_) % 78001u) - 39000; };
		const auto signed24 = [&hash](const u32 salt_) { return static_cast<f32>(static_cast<s32>(hash(salt_) >> 8u) - 8388608); };

		auto result = Sample {};
		for (auto axis = 0uz; axis < 3uz; ++axis) {
			const auto salt = static_cast<u32>(axis);
			result.camCell[axis] = wide(salt);
			result.cell[axis] = (index_ & 1u) == 0u ?
				result.camCell[axis] + static_cast<s32>(hash(3u + salt) % 9u) - 4 :
				wide(3u + salt);
			if ((index_ & 3u) == 0u) {
				result.cell[axis] += 1 << 30;
				result.camCell[axis] += 1 << 30;
			}
			result.offset[axis] = signed24(6u + salt) * 0x1p-16F;
			result.camOffset[axis] = signed24(9u + salt) * 0x1p-15F;
		}
		return result;
	}

	math::fvec4 twin(const u32 x_, const u32 y_) {
		const auto s = sample(y_ * extent + x_);
		return math::fvec4 { cameraRelative(s.cell, s.offset, s.camCell, s.camOffset, 256.F), 1.F };
	}

	CheckResult withinDoubleReference(ref<const Raster> actual_, ref<const Raster>) {
		return within(
			"withinDoubleReference",
			actual_,
			0x1p-24,
			[](const u32 x_, const u32 y_, const u32 channel_) {
				if (channel_ == 3u) {
					return 1.0;
				}

				const auto s = sample(y_ * extent + x_);
				const auto axis = static_cast<size_t>(channel_);
				return (static_cast<f64>(s.cell[axis]) - static_cast<f64>(s.camCell[axis])) * 256.0 +
					(static_cast<f64>(s.offset[axis]) - static_cast<f64>(s.camOffset[axis]));
			}
		);
	}

	CheckResult withinTwinTolerance(ref<const Raster> actual_, ref<const Raster> expected_) {
		return within(
			"withinTwinTolerance",
			actual_,
			0x1p-22,
			[&expected_](const u32 x_, const u32 y_, const u32 channel_) {
				return static_cast<f64>(expected_.at(x_, y_)[static_cast<size_t>(channel_)]);
			}
		);
	}

	template <typename Reference_>
	CheckResult within(StringView name_, ref<const Raster> actual_, const f64 slope_, Reference_ reference_) {

		auto result = CheckResult { .name = String { name_ }, .passed = true, .failing = 0u, .measured = 0.F, .failingTexels = {} };
		for (auto y = 0u; y < actual_.extent.y; ++y) {
			for (auto x = 0u; x < actual_.extent.x; ++x) {
				auto failed = false;
				for (auto channel = 0u; channel < 4u; ++channel) {
					const auto r = reference_(x, y, channel);
					const auto error = std::abs(static_cast<f64>(actual_.at(x, y)[static_cast<size_t>(channel)]) - r);
					const auto bound = 0x1p-15 + slope_ * std::abs(r);

					// Measured is the worst error as a share of its bound; a NaN fails.
					result.measured = std::max(result.measured, static_cast<f32>(error / bound));
					failed = failed || not (error <= bound);
				}

				if (not failed) {
					continue;
				}

				result.passed = false;
				++result.failing;
				if (result.failingTexels.size() < listCap) {
					result.failingTexels.emplace_back(x, y);
				}
			}
		}
		return result;
	}

	Report runCameraRelative(ref<const sptr<engine::graphics::Device>> device_, StringView name_, Kernel kernel_) {
		return runFunction(
			device_,
			FunctionTestDesc {
				.name = name_,
				.fragmentAsl = fragment,
				.extent = math::uivec2 { extent, extent },
				.expected = twin,
				.inputs = [](const u32 x_, const u32 y_) { return "index=" + std::to_string(y_ * extent + x_); },
				.contract = { { std::move(kernel_) } },
				.dynamicRendering = true
			}
		);
	}
}
