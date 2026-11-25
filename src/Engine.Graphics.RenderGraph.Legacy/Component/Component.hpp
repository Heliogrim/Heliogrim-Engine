#pragma once

#include "../__fwd.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
#endif

namespace hg::engine::render::graph::legacy {
	class Component :
		public InheritBase<Component> {
	public:
		using this_type = Component;

	protected:
		Component() noexcept = default;

	public:
		~Component() noexcept override = default;

	public:
		virtual void mount(nmpt<const Node> target_);

		virtual void mounted(nmpt<const Component> mounted_);

		virtual void unmount(nmpt<const Node> target_);

		virtual void unmounted(nmpt<const Component> unmounted_);
	};
}
