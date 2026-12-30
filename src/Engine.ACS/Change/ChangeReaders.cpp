#include "ChangeReaders.hpp"

#include "../Component/HierarchyComponent.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Reflect;

using namespace hg::engine::acs;
using namespace hg;

void ChangeReaders::apply(ref<Kind> kind_, const u32 reader_, const std::span<const ChangeWish> wishes_) noexcept {
	const auto bit = 1u << reader_;
	kind_.readers.transform &= ~bit;
	kind_.readers.render &= ~bit;
	const auto values = wantedOf(wishes_, *kind_.meta);
	kind_.readers.transform |= values.transform ? bit : 0u;
	kind_.readers.render |= values.render ? bit : 0u;
}

ChangeKinds ChangeReaders::wantedOf(const std::span<const ChangeWish> wishes_, ref<const MetaClass> meta_) noexcept {
	ChangeKinds values {};
	for (const auto& wish : wishes_) {
		if (meta_.is(wish.kind)) {
			values.transform |= wish.values.transform;
			values.render |= wish.values.render;
		}
	}
	return values;
}

ChangeReaders::Added ChangeReaders::add(const std::span<const ChangeWish> wishes_) {
	// One entry per kind, so that equal wishes compare equal.
	Vector<ChangeWish> wishes {};
	for (const auto& wish : wishes_) {
		const auto found = std::ranges::find(wishes, wish.kind, &ChangeWish::kind);
		if (found == wishes.end()) {
			wishes.push_back(wish);

		} else {
			found->values.transform |= wish.values.transform;
			found->values.render |= wish.values.render;
		}
	}

	const auto same = [&wishes](ref<const Reader> reader_) {
		return reader_.uses != 0u && reader_.wishes.size() == wishes.size() && std::ranges::all_of(
			wishes,
			[&reader_](ref<const ChangeWish> wish_) {
				return std::ranges::any_of(
					reader_.wishes,
					[&wish_](ref<const ChangeWish> other_) {
						return other_.kind == wish_.kind && other_.values.transform == wish_.values.transform &&
							other_.values.render == wish_.values.render;
					}
				);
			}
		);
	};

	return withLock(_lck, [&] {
		if (const auto found = std::ranges::find_if(_readers, same); found != _readers.end()) {
			++found->uses;
			return Added { static_cast<ChangeReaderId>(found - _readers.begin()), false };
		}

		const auto free = std::ranges::find(_readers, 0u, &Reader::uses);
		::hg::assertrt(free != _readers.end());

		const auto index = static_cast<u32>(free - _readers.begin());
		free->wishes = std::move(wishes);
		free->uses = 1u;
		_registered.fetch_add(1u, std::memory_order::relaxed);
		for (auto& [type, kind] : _kinds) {
			apply(kind, index, free->wishes);
		}

		return Added { static_cast<ChangeReaderId>(index), true };
	});
}

bool ChangeReaders::remove(const ChangeReaderId reader_) noexcept {
	return withLock(_lck, [&] {
		const auto index = static_cast<u32>(reader_);
		auto& reader = _readers[index];
		::hg::assertd(reader.uses != 0u);
		if (--reader.uses != 0u) {
			return false;
		}

		_registered.fetch_sub(1u, std::memory_order::relaxed);
		reader.wishes.clear();
		for (auto& [type, kind] : _kinds) {
			apply(kind, index, {});
		}
		return true;
	});
}

void ChangeReaders::wantedBy(
	const std::span<const ptr<HierarchyComponent>> components_,
	const std::span<KindReaders> out_
) {
	withLock(_lck, [&] {
		ptr<const MetaClass> last = nullptr;
		for (auto at = 0uLL; at < components_.size(); ++at) {
			const auto* const meta = components_[at]->getMetaClass();
			if (meta == last) {
				out_[at] = out_[at - 1uLL];
				continue;
			}

			last = meta;
			const auto [where, inserted] = _kinds.try_emplace(meta->typeId(), Kind { meta });
			if (inserted) {
				for (u32 index = 0u; index < capacity; ++index) {
					apply(where->second, index, _readers[index].wishes);
				}
			}
			out_[at] = where->second.readers;
		}
	});
}
