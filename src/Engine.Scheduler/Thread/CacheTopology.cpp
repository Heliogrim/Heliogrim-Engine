#include "CacheTopology.hpp"

#ifdef WIN32
#include <Engine.Common/stdafx.h>
/**/
#include <processthreadsapi.h>
#endif

import Engine.Common;
import std;

using namespace hg::engine::scheduler::thread;
using namespace hg;

u32 CacheTopology::awayWorkers(const u32 workers_, const u32 minWorkers_) const noexcept {

	if (groups.size() != 2uLL || groups[1].empty()) {
		return 0uL;
	}

	const auto first = static_cast<u64>(groups[0].size());
	const auto second = static_cast<u64>(groups[1].size());
	const auto away = static_cast<u32>(static_cast<u64>(workers_) * second / (first + second));

	// the first group is the larger one, so it has enough workers if the second has
	return away >= minWorkers_ ? away : 0uL;
}

CacheTopology CacheTopology::fromCpuSets([[maybe_unused]] const std::span<const std::byte> records_) {

	auto topology = CacheTopology {};

	#ifdef WIN32
	auto caches = Vector<u32> {};
	auto offset = std::size_t { 0uLL };

	constexpr auto headerSize = sizeof(SYSTEM_CPU_SET_INFORMATION::Size) + sizeof(SYSTEM_CPU_SET_INFORMATION::Type);
	while (records_.size() - offset >= headerSize) {

		// records have their own size and no promised alignment, so each is copied out
		auto record = SYSTEM_CPU_SET_INFORMATION {};
		const auto left = records_.size() - offset;
		std::memcpy(&record, records_.data() + offset, left < sizeof(record) ? left : sizeof(record));

		if (record.Size == 0uL || record.Size > left) {
			break;
		}

		offset += record.Size;
		if (record.Type != CpuSetInformation || record.Size < sizeof(record)) {
			continue;
		}

		// the cache index is only unique inside its processor group
		const auto cache = (static_cast<u32>(record.CpuSet.Group) << 8uL) | record.CpuSet.LastLevelCacheIndex;
		const auto group = static_cast<std::size_t>(std::ranges::find(caches, cache) - caches.begin());

		if (group == caches.size()) {
			caches.push_back(cache);
			topology.groups.emplace_back();
		}
		topology.groups[group].push_back(record.CpuSet.Id);
	}

	std::ranges::stable_sort(
		topology.groups,
		std::ranges::greater {},
		[](ref<const Vector<u32>> ids_) { return ids_.size(); }
	);
	#endif

	return topology;
}

CacheTopology CacheTopology::query() {

	#ifdef WIN32
	auto size = ULONG { 0uL };
	::GetSystemCpuSetInformation(nullptr, 0uL, &size, ::GetCurrentProcess(), 0uL);

	auto records = Vector<std::byte>(size);
	const auto data = reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(records.data());

	if (size == 0uL || not ::GetSystemCpuSetInformation(data, size, &size, ::GetCurrentProcess(), 0uL)) {
		return {};
	}

	return fromCpuSets(std::span<const std::byte> { records.data(), size });
	#else
	return {};
	#endif
}
