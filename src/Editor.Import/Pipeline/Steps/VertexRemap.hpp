#pragma once

#include "../../Scene/NeutralScene.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::import {
	/**
	 * Rebuilds every stream (and morph stream) of the primitive so new vertex `i` copies old vertex `source_[i]`, then sets `indices`.
	 *
	 * Pre: every entry of `source_` is below the old vertex count.
	 */
	void remapVertices(ref<Mesh::Primitive> p_, ref<const Vector<u32>> source_, mref<Vector<u32>> indices_);

	/** Drops the morph normal and tangent deltas, which a recompute of the base shading makes stale. */
	void dropMorphShading(ref<Mesh::Primitive> p_);

	/** Hash for the (vertex, attribute bits) dedupe keys of the recompute steps. */
	template <std::size_t N>
	struct ArrayHash {
		[[nodiscard]] std::size_t operator()(ref<const std::array<u32, N>> key_) const noexcept {
			return hash::fnv1a(std::span<const char> { reinterpret_cast<ptr<const char>>(key_.data()), N * sizeof(u32) });
		}
	};
}
