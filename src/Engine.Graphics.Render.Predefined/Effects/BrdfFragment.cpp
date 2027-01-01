module;

module Engine.Graphics.Render.Predefined;

import Engine.Accel.Lang;
import Engine.Common;
import std;

using namespace hg::engine::accel::lang;
using namespace hg::engine;
using namespace hg;

namespace {
	constexpr auto includeSource = R"ASL(
#include <shared/math.asl>
#include <shared/pbr.asl>
#include <shared/tonemap.asl>
)ASL"_asl;

	// Replaces `shader/brdf/brdf.fs.asl` and `shader/shared/lighting.brdf.asl`, which the engine no longer reads.
	constexpr auto materialSource = R"ASL(
const SHADOW_CASCADE_PCF_RANGE: s32 = 1;
const SHADOW_CASCADE_COUNT: u32 = 4u;

struct GlslDirShadow {
	f32mat4[4] cascadeViewProj;
	f32vec4 cascadeDepth;

	u32 lightSlot;
};

@input (mode = bind, id = "view", class = uniform) block camera { f32mat4 mvp; f32mat4 proj; f32mat4 view; };
@input (mode = bind, id = "lights", class = storage, access = read) block sl { SceneLight[] lights; };
@input (mode = bind, id = "shadows", class = storage, packing = std140) block shadows { GlslDirShadow[] shadows; };

@input (mode = bind, id = "brdf-lut", class = texture) texture2d brdf_lut;
@input (mode = bind, id = "brdf-lut-sampler", class = sampler) sampler brdf_lut_sampler;
@input (mode = bind, id = "brdf-pref", class = texture) texturecube brdf_pref;
@input (mode = bind, id = "brdf-pref-sampler", class = sampler) sampler brdf_pref_sampler;
@input (mode = bind, id = "brdf-irrad", class = texture) texturecube brdf_irrad;
@input (mode = bind, id = "brdf-irrad-sampler", class = sampler) sampler brdf_irrad_sampler;
@input (mode = bind, id = "mat-static-1", class = texture) texture2d mat_normal;
@input (mode = bind, id = "mat-static-1-sampler", class = sampler) sampler mat_normal_sampler;
@input (mode = bind, id = "shadow-dir", class = texture) texture2darray shadow_dir;
@input (mode = bind, id = "shadow-dir-sampler", class = sampler) sampler shadow_dir_sampler;

fn linearFalloff(dist: f32, imd: f32) -> f32 {
	return 1.0 - saturate(dist * imd);
}

fn spotlightFalloff(dist: f32, imd: f32) -> f32 {
	let d2 = dist * dist;
	let fac = d2 * imd * imd;
	let sfac = max(1.0 - fac * fac, 0.0);
	return (sfac * sfac) / max(d2, 0.0001);
}

fn spotlightAngle(ltp: f32vec3, ld: f32vec3, inner: f32, outer: f32) -> f32 {
	let scale = 1.0 / max(inner - outer, 0.0001);
	let fac = saturate((dot(-normalize(ld), ltp) - outer) * scale);
	return fac * fac;
}

fn lightSpot(l: SceneLight, position: f32vec3) -> f32vec3 {
	let diff = l.position.xyz - position;
	let ltp = normalize(diff);
	let attenuation = spotlightFalloff(length(diff), 1.0 / l.limit) * spotlightAngle(ltp, l.direction.xyz, l.cosInner, l.cosOuter);
	return l.luminance.rgb * attenuation;
}

fn lightPoint(l: SceneLight, position: f32vec3) -> f32vec3 {
	return l.luminance.rgb * linearFalloff(length(l.position.xyz - position), 1.0 / l.limit);
}

fn lightDirectional(l: SceneLight) -> f32vec3 {
	return l.luminance.rgb;
}

fn shadowReprojectFilter(pos: f32vec4, offset: f32vec2, cascade: u32, bias: f32) -> f32 {
	let occluded = 0.07;
	let unoccluded = 1.0;

	if (0.0 < pos.z && pos.z < 1.0) {
		let st = pos.xy + offset;
		// explicit lod: quads straddling a cascade seam use different matrices, implicit derivatives pick a wrong mip
		let dist = sample_lod(shadow_dir, shadow_dir_sampler, f32vec3(st, f32(cascade)), 0.0).r;
		if (pos.z + bias > dist) {
			return occluded;
		}
	}
	return unoccluded;
}

fn shadowAttenuationPcf(pos: f32vec4, cascade: u32, bias: f32) -> f32 {
	let dim = texture_size(shadow_dir, shadow_dir_sampler, 0).xy;
	let dx = 1.0 / f32(dim.x);
	let dy = 1.0 / f32(dim.y);

	let sf = 0.0;
	let samples = 0;
	for (let y = -SHADOW_CASCADE_PCF_RANGE; y <= SHADOW_CASCADE_PCF_RANGE; ++y) {
		for (let x = -SHADOW_CASCADE_PCF_RANGE; x <= SHADOW_CASCADE_PCF_RANGE; ++x) {
			sf += shadowReprojectFilter(pos, f32vec2(dx * f32(x), dy * f32(y)), cascade, bias);
			samples += 1;
		}
	}
	return sf / f32(samples);
}

fn shadowAttenuation(worldPosition: f32vec4, ndl: f32) -> f32 {
	let viewPosition = camera.view * worldPosition;

	let cascade = 0u;
	for (let i = 0u; i < SHADOW_CASCADE_COUNT - 1u; ++i) {
		if (viewPosition.z > shadows.shadows[0].cascadeDepth[i]) {
			cascade = i + 1u;
		}
	}

	let tndcMat = f32mat4(
		0.5, 0.0, 0.0, 0.0,
		0.0, 0.5, 0.0, 0.0,
		0.0, 0.0, 1.0, 0.0,
		0.5, 0.5, 0.0, 1.0
	);

	let bias = clamp(0.005 * tan(acos(ndl)), 0.0, 0.01);
	bias *= 1.0 / (shadows.shadows[0].cascadeDepth[cascade] * -pow(0.25, f32(cascade + 1u) / 2.0));

	let shadowPosition = (tndcMat * shadows.shadows[0].cascadeViewProj[cascade]) * f32vec4(worldPosition.xyz, 1.0);
	return shadowAttenuationPcf(shadowPosition / shadowPosition.w, cascade, bias);
}

fn fresnelSchlickRough(theta: f32, f0: f32vec3, rough: f32) -> f32vec3 {
	return f0 + (max(f32vec3(1.0 - rough), f0) - f0) * pow(1.0 - theta, 5.0);
}

fn prefilteredReflection(r: f32vec3, rough: f32) -> f32vec3 {
	let lod = rough * 9.0;
	let lodF = floor(lod);
	let lodC = ceil(lod);

	let lower = sample_lod(brdf_pref, brdf_pref_sampler, r, lodF).rgb;
	let upper = sample_lod(brdf_pref, brdf_pref_sampler, r, lodC).rgb;
	return mix(lower, upper, lod - lodF);
}

fn getMappedNormal(uv: f32vec3) -> f32vec3 {
	let sparse = f32vec4(0.0);
	let code = sample_sparse(mat_normal, mat_normal_sampler, uv.xy, sparse);

	let normMinLod = 1.0;
	while (!sparse_resident(code) && normMinLod < 14.0) {
		code = sample_sparse_clamp(mat_normal, mat_normal_sampler, uv.xy, normMinLod, sparse);
		normMinLod += 1.0;
	}

	if (!sparse_resident(code)) {
		sparse = f32vec4(0.5, 0.5, 1.0, 0.0);
	}
	return sparse.rgb;
}

fn calcNormal(worldPosition: f32vec4, worldNormal: f32vec4, uv: f32vec3) -> f32vec3 {
	let pdx = dFdx(worldPosition.xyz);
	let pdy = dFdy(worldPosition.xyz);
	let st1 = dFdx(f32vec3(uv.xy, 0.0));
	let st2 = dFdy(f32vec3(uv.xy, 0.0));

	let t = (st2.y * pdx - st1.y * pdy) / (st1.x * st2.y - st2.x * st1.y);
	let n = normalize(worldNormal.xyz);
	t = normalize(t - n * dot(n, t));
	let b = normalize(cross(n, t));
	let tbn = f32mat3(t, b, n);

	return normalize(tbn * (getMappedNormal(uv) * 2.0 - 1.0));
}

fn shadeLight(slot: u32, worldPosition: f32vec4, normal: f32vec3, vd: f32vec3, ndvd: f32, albedo: f32vec3, f0: f32vec3, roughness: f32, metalness: f32) -> f32vec3 {
	let l = &sl.lights[slot];

	let radiance = f32vec3(0.0);
	let ltp = normalize(l.position.xyz - worldPosition.xyz);
	if (l.kind == 1u) {
		ltp = normalize(-l.direction.xyz);
		radiance = lightDirectional(l);

		if (slot == shadows.shadows[0].lightSlot) {
			radiance = radiance * shadowAttenuation(worldPosition, saturate(dot(normal, ltp)));
		}
	} else if (l.kind == 2u) {
		radiance = lightPoint(l, worldPosition.xyz);
	} else if (l.kind == 3u) {
		radiance = lightSpot(l, worldPosition.xyz);
	}

	let h = normalize(vd + ltp);
	let ndl = saturate(dot(normal, ltp));
	let ndh = saturate(dot(normal, h));
	let ldh = saturate(dot(ltp, h));
	if (ndl <= 0.0 || max(radiance.x, radiance.y, radiance.z) <= 0.0) { return f32vec3(0.0); }

	let d = ndfGgx(ndh, roughness);
	let g = geoSchlickSmith(ndl, ndvd, roughness);
	let f = fresnelSchlick(ldh, f0);

	let num = d * g * f;
	let denom = 4.0 * ndvd * ndl;

	let fd = disneyDiffuse(ndvd, ndl, ldh, roughness);
	let dc = albedo * (1.0 - metalness);
	let kd = (1.0 - f) * dc;
	let ct = num / max(denom, EPSILON_F32);

	return (kd * fd + ct) * radiance * ndl;
}

fn ColorBrdf(worldPosition: f32vec4, normal: f32vec3, albedo: f32vec3, ao: f32, roughness: f32, metalness: f32) -> f32vec3 {
	let copos = inverse(camera.view)[3].xyz;
	let vd = normalize(copos - worldPosition.xyz);
	let ndvd = saturate(dot(normal, vd));
	let reflection = reflect(-vd, normal);

	let f0 = mix(f32vec3(0.04), albedo, metalness);

	let lo = f32vec3(0.0);
	let directionals = min(state.values[1], LIGHT_DIRECTIONALS);
	for (let i = 0u; i < directionals; ++i) {
		lo += shadeLight(list.slots[i], worldPosition, normal, vd, ndvd, albedo, f0, roughness, metalness);
	}

	let pixel = u32vec2(u32(frag_coord.x), u32(frag_coord.y));
	let cell = lightCell(pixel, (grid.view * f32vec4(worldPosition.xyz, 1.0)).z);
	for (let i = 0u; i < cell.y; ++i) {
		lo += shadeLight(lightSlot(cell, i), worldPosition, normal, vd, ndvd, albedo, f0, roughness, metalness);
	}

	let ks = fresnelSchlickRough(ndvd, f0, roughness);
	let kd = (1.0 - ks) * (1.0 - metalness);

	let brdf = sample(brdf_lut, brdf_lut_sampler, f32vec2(ndvd, roughness)).rg;
	let preflec = prefilteredReflection(reflection, roughness);
	let irradiance = sample(brdf_irrad, brdf_irrad_sampler, normal).rgb;

	let irrDiff = irradiance * albedo;
	let rspec = preflec * (ks * brdf.x + brdf.y);
	let ambient = (kd * irrDiff + rspec) * ao;

	return ambient + lo;
}

@input (mode = forward, id = "world-position") f32vec4 world_position;
@input (mode = forward, id = "world-normal") f32vec4 world_normal;
@input (mode = forward, id = "local-uv") f32vec3 local_uv;

@input (mode = bind, id = "mat-static-0", class = texture) texture2d mat_albedo;
@input (mode = bind, id = "mat-static-0-sampler", class = sampler) sampler mat_albedo_sampler;
@input (mode = bind, id = "mat-static-2", class = texture) texture2d mat_arm;
@input (mode = bind, id = "mat-static-2-sampler", class = sampler) sampler mat_arm_sampler;

@output (mode = forward, id = "color") f32vec4 color;
@output (mode = forward, id = "depth") implicit f32 depth;

fn main() {
	let albedo = sample(mat_albedo, mat_albedo_sampler, local_uv.xy).rgb;
	let normal = calcNormal(world_position, world_normal, local_uv);
	let arm = sample(mat_arm, mat_arm_sampler, local_uv.xy).rgb;

	let lit = ColorBrdf(world_position, normal, albedo, arm.r, arm.g, arm.b);
	let mapped = tonemapAces(lit);
	color = f32vec4(pow(mapped, f32vec3(1.0 / 2.2)), 1.0);
}
)ASL"_asl;
}

AslSource engine::render::brdfFragmentSource() {
	// includes come before every declaration
	static const auto source = std::format(
		"{}{}{}{}",
		includeSource.text(),
		lightGridSource().text(),
		lightGridReadSource().text(),
		materialSource.text()
	);
	return AslSource { source };
}
