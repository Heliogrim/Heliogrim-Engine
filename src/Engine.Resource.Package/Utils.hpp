#pragma once

#include <Engine.Common/Sal.hpp>

#include "Header/PackageHeader.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::resource::package {
	[[nodiscard]] constexpr streamoff computeFooterOffset(_In_ ref<const PackageHeader> header_) noexcept {
		return static_cast<streamsize>(sizeof(PackageHeader) + header_.packageSize);
	}

	[[nodiscard]] constexpr streamoff computeContentBase(_In_ ref<const PackageHeader> header_) noexcept {
		return header_.version >= 2uLL ? static_cast<streamoff>(8192LL) : static_cast<streamoff>(sizeof(PackageHeader));
	}

	[[nodiscard]] constexpr streamsize computeContentSize(_In_ ref<const PackageHeader> header_) noexcept {
		if (header_.version >= 2uLL) {
			return static_cast<streamsize>(header_.packageSize);
		}

		if (header_.indexOffset == 0) { return 0LL; }
		return static_cast<streamsize>(header_.indexOffset - sizeof(PackageHeader));
	}
}
