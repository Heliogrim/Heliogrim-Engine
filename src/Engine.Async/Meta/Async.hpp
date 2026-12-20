#pragma once

namespace hg {
	struct async_t {
		constexpr explicit async_t() = default;
	};

	namespace traits {
		inline constexpr async_t async;
	};

	struct sync_t {
		constexpr explicit sync_t() = default;
	};

	namespace traits {
		inline constexpr sync_t sync;
	};
}
