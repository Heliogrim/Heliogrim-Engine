#pragma once

#include "Declaration.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/**
	 * A renderer's skeleton: the slots blocks order against, in stage order.
	 */
	class Shape {
	public:
		using this_type = Shape;

	public:
		Shape(StringView name_, Vector<SlotId> orderedSlots_);

		~Shape();

	private:
		String _name;
		Vector<SlotId> _slots;

	public:
		[[nodiscard]] StringView name() const noexcept;

		[[nodiscard]] ref<const Vector<SlotId>> slots() const noexcept;
	};
}
