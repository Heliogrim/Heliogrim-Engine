#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene.Gpu;
import glm;
import std;
#endif

namespace hg::test {
	/** Looks along -z from x = `x_`, from 1 m to 100 m. */
	[[nodiscard]] inline engine::graphics::scene::ViewRecord viewAt(const f32 x_) {
		const auto eye = math::fvec3 { x_, 0.F, 0.F };
		auto desc = engine::graphics::scene::ViewDesc {};
		desc.view = math::lookAt(eye, eye + math::fvec3 { 0.F, 0.F, -1.F }, math::fvec3 { 0.F, 1.F, 0.F });
		desc.projection = math::perspective(math::pih_f, 1.F, 1.F, 100.F);
		desc.extent = { 1024.F, 1024.F };
		return engine::graphics::scene::makeViewRecord(desc);
	}

	/** A static block in front of `viewAt(x_)`, each instance with one section of one item. */
	[[nodiscard]] inline engine::graphics::scene::StaticNode blockAt(const f32 x_, const u32 count_) {
		return engine::graphics::scene::StaticNode {
			.bounds = { .min = { x_ - 1.F, -1.F, -21.F }, .max = { x_ + 1.F, 1.F, -19.F } },
			.count = count_,
			.draws = { .pairs = count_, .items = count_ }
		};
	}

	/** One unit of one view for each of the first `count_` views. */
	[[nodiscard]] inline Vector<engine::graphics::scene::BatchUnit> singles(const u32 count_) {
		auto out = Vector<engine::graphics::scene::BatchUnit> {};
		for (auto i = 0u; i < count_; ++i) {
			out.emplace_back(0u, i);
		}

		return out;
	}
}
