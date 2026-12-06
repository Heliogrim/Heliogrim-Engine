#pragma once

#include "NeutralScene.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::import {
	enum class PartKind : u8 {
		eMesh,
		eMaterial,
		eImage,
		eSkin,
		eAnimation,
		eNode
	};

	/**
	 * One key per part of `kind_`. `nodeOfPart_[i]` is the node that carries mesh or skin `i` (`noIndex` for none);
	 * a part without a node keys as `kind:#/name`; it is ignored for the other kinds, which key by their own names.
	 */
	[[nodiscard]] Vector<PartKey> makePartKeys(const PartKind kind_, ref<const NeutralScene> scene_, std::span<const u32> nodeOfPart_);
}
