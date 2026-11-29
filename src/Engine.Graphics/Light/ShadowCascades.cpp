#include "ShadowCascades.hpp"

import Engine.Common;
import std;

using namespace hg::engine::graphics;
using namespace hg;

GlslDirectionalShadow hg::engine::graphics::computeDirectionalCascades(
	ref<const math::mat4> view_,
	ref<const math::mat4> projection_,
	ref<const math::fvec3> lightDirection_
) {
	constexpr float lambda = 0.95F;

	/**/

	constexpr float zNear = 0.5F;
	constexpr float zFar = 48.F;
	const auto clipRange = std::abs(zFar - zNear);

	const auto minZ = zNear;
	const auto maxZ = zNear + clipRange;
	const auto ratio = maxZ / minZ;

	f32 splits[cascadeCount] {};

	for (auto i = 0u; i < cascadeCount; ++i) {

		const auto p = (i + 1u) / static_cast<f32>(cascadeCount);
		const auto log = minZ * math::powf(ratio, p);
		const auto uniform = minZ + clipRange * p;
		const auto d = lambda * (log - uniform) + uniform;

		splits[i] = (d - zNear) / clipRange;
	}

	/**/

	const auto invCamVp = (projection_ * view_).inverse();

	/**/

	GlslDirectionalShadow storeShadow {
		{
			math::mat4::make_identity(), math::mat4::make_identity(),
			math::mat4::make_identity(), math::mat4::make_identity()
		},
		{ 0.F, 0.F, 0.F, 0.F }
	};

	/**/

	auto splitDist = splits[0u];
	auto prevSplitDist = 0.F;

	for (auto c = 0u; c < cascadeCount; ++c) {

		math::vec3 orthoFrustum[8] = {
			math::vec3 { -1.F, 1.F, 0.F },
			math::vec3 { 1.F, 1.F, 0.F },
			math::vec3 { 1.F, -1.F, 0.F },
			math::vec3 { -1.F, -1.F, 0.F },
			math::vec3 { -1.F, 1.F, 1.F },
			math::vec3 { 1.F, 1.F, 1.F },
			math::vec3 { 1.F, -1.F, 1.F },
			math::vec3 { -1.F, -1.F, 1.F }
		};

		for (auto i = 0u; i < 8u; ++i) {
			const auto invCorner = invCamVp * math::vec4(orthoFrustum[i], 1.F);
			orthoFrustum[i] = invCorner / invCorner.w;
		}

		for (auto i = 0u; i < 4u; ++i) {
			const auto dist = orthoFrustum[i + 4u] - orthoFrustum[i];
			orthoFrustum[i + 4u] = orthoFrustum[i] + (dist * splitDist);
			orthoFrustum[i] = orthoFrustum[i] + (dist * prevSplitDist);
		}

		math::vec3 orthoCenter {};
		for (auto i = 0u; i < 8u; ++i) {
			orthoCenter += (orthoFrustum[i] / 8.F);
		}

		auto radius = 0.F;
		for (auto i = 0u; i < 8u; ++i) {
			const auto dist = (orthoFrustum[i] - orthoCenter).length();
			radius = std::max(radius, dist);
		}
		radius = math::ceilf(radius * 16.F) / 16.F;

		const auto maxExt = math::fvec3 { radius };
		const auto minExt = -maxExt;

		/**/

		const auto castOrigin = orthoCenter - lightDirection_ * -minExt.z;
		const auto castTarget = orthoCenter;

		auto projection = math::ortho(minExt.x, maxExt.x, minExt.y, maxExt.y, 0.F, maxExt.z - minExt.z);
		const auto view = math::lookAt(
			castOrigin,
			castTarget,
			(lightDirection_ - math::vec3_down).zero() ? math::vec3_right : math::vec3_up
		);

		/**/

		storeShadow.shadowViewProj[c] = projection * view;
		storeShadow.cascadeDepth[c] = zNear + splitDist * clipRange;

		prevSplitDist = splitDist;
		splitDist = splits[std::min(c + 1u, cascadeCount - 1u)];
	}

	return storeShadow;
}
