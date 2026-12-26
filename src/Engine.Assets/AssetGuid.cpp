#include "AssetGuid.hpp"

import Engine.Common;

using namespace hg;

AssetGuid hg::generate_unstable_asset_guid() {
	static std::atomic_uint_fast32_t ai { 1 };

	const auto pre = ai.fetch_add(1, std::memory_order_acq_rel);

	// Counter plus clock, not a random guid; use generate_asset_guid() for a real one.
	const auto tt = std::chrono::high_resolution_clock::now().time_since_epoch().count();

	return { pre, 0, 0, static_cast<u64>(tt) };
}

AssetGuid hg::generate_asset_guid() {

	AssetGuid guid {};
	GuidGenerate(guid);

	return guid;
}
