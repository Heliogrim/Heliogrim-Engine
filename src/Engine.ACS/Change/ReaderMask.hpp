#pragma once

#include "ChangeKinds.hpp"
#include "NumberPage.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::acs {
	/** What one reader wants of the places of one page. */
	struct ReaderMask {
	public:
		std::array<u32, NumberPage::groupCount> transform {};
		std::array<u32, NumberPage::groupCount> render {};

	public:
		void want(const u32 group_, const u32 bit_, const ChangeKinds values_) noexcept {
			transform[group_] |= static_cast<u32>(values_.transform) << bit_;
			render[group_] |= static_cast<u32>(values_.render) << bit_;
		}

		void drop(const u32 group_, const u32 places_) noexcept {
			transform[group_] &= ~places_;
			render[group_] &= ~places_;
		}
	};
}
