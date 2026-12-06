#pragma once

#include "IndexKind.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets;
import Engine.Common;
import std;
#endif

namespace hg::engine::assets::system {
	class IndexSoftFailure final :
		public std::runtime_error {
	public:
		IndexSoftFailure(const IndexKind index_, const AssetGuid present_) noexcept :
			std::runtime_error("Index failed to handle asset, but is recoverable."),
			index(index_),
			present(present_) {}

	public:
		IndexKind index;
		AssetGuid present;
	};
}
