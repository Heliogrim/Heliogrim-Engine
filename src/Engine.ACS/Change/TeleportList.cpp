#include "TeleportList.hpp"

#include "../ActorModule.hpp"
#include "../Registry.hpp"
#include "../Component/HierarchyComponent.hpp"

import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

void TeleportList::record(const ChangeNumber number_, const Uid actor_, const ComponentSerial serial_) {
	withLock(_lck, [&] {
		auto& entries = _entries[actor_];
		const auto at = std::ranges::find(entries, serial_, &Entry::serial);
		if (at == entries.end()) {
			entries.emplace_back(serial_, number_);
			_count.fetch_add(1u, std::memory_order_release);
			return;
		}

		*at = Entry { serial_, number_ };
	});
}

void TeleportList::prune(const ChangeNumber now_) {
	withLock(_lck, [&] {
		for (auto at = _entries.begin(); at != _entries.end();) {
			const auto dropped = std::erase_if(
				at->second,
				[now_](ref<const Entry> entry_) { return now_.value - entry_.number.value > window; }
			);
			_count.fetch_sub(static_cast<u32>(dropped), std::memory_order_release);
			at = at->second.empty() ? _entries.erase(at) : std::next(at);
		}
	});
}

bool TeleportList::teleportedSince(
	ref<const HierarchyComponent> component_,
	const ChangeNumber seen_,
	const ChangeNumber now_
) const {
	if (now_.value - seen_.value > window) {
		return true;
	}

	if (_count.load(std::memory_order_acquire) == 0u) {
		return false;
	}

	const auto registry = engine::ActorModule::get()->getRegistry();
	return withLock(_lck, [&] {
		for (const auto* component = &component_; component != nullptr; component = component->getParentComponent()) {
			const auto* const owner = component->getOwner();
			if (owner == nullptr) {
				continue;
			}

			const auto found = _entries.find(registry->handleOf(*owner).uid());
			if (found == _entries.end()) {
				continue;
			}

			const auto at = std::ranges::find(found->second, component->serial(), &Entry::serial);
			if (at != found->second.end() && at->number > seen_) {
				return true;
			}
		}

		return false;
	});
}
