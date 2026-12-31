#pragma once

namespace hg::engine::acs {
	struct ChangeKinds {
	public:
		// Own transform changed, or that of a component above it.
		bool transform = false;
		// Any other stored value of the component changed.
		bool value = false;
	};
}
