#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow {
	class BindingBase;
}

namespace hg::engine::reflow {
	/* Drops the expired bindings and marks the others due. */
	void notifyBindings(ref<Vector<wptr<BindingBase>>> bindings_);

	/* Drops the expired bindings and appends binding_ unless it is already there. */
	void subscribeBinding(ref<Vector<wptr<BindingBase>>> bindings_, ref<const sptr<BindingBase>> binding_);
}
