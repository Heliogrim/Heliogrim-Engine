#include "LevelAsset.hpp"

#include <Engine.Common/String/Utf8String.hpp>

import Engine.Asserts;
import Engine.Common;
import Engine.Serialization;
import std;

using namespace ::hg::engine::serialization;
using namespace ::hg::engine::assets;
using namespace ::hg;

template <>
void access::Structure<LevelAsset>::serialize(const LevelAsset& self_, mref<StructScopedSlot> record_) {

	const auto levelData = self_._levelData.encode();
	// Callers pre-check `getLevelData().encode()`; a save must not silently lose the level data.
	if (not levelData.has_value()) {
		::hg::panic("Failed to serialize level data: not encodable; callers must precheck via checkStoreAllowed.");
	}

	record_.insertSlot<String>("levelData") << toByteString(*levelData);

	/**/

	access::Structure<Asset>::serialize(self_, ::hg::move(record_));
}

template <>
void access::Structure<LevelAsset>::hydrate(cref<StructScopedSlot> record_, LevelAsset& target_) {

	access::Structure<Asset>::hydrate(record_, target_);

	/**/

	String levelData {};
	record_.getSlot<String>("levelData") >> levelData;
	target_._levelData = {};
	if (levelData.empty()) {
		return;
	}

	// Note: "archive://xxxx-xx-xx-xxxxxxxx" -> "xxxx-xx-xx-xxxxxxxx"
	const auto prefix = storage::ArchiveScheme.size() + 3uLL;
	const auto archiveGuid = levelData.starts_with(storage::ArchiveScheme) && levelData.size() > prefix ?
		try_decode_guid4228(StringView { levelData }.substr(prefix)) :
		None;
	if (archiveGuid.has_value()) {
		target_._levelData = storage::ArchiveUrl { resource::ArchiveGuid::from(archiveGuid.value()) };
		return;
	}

	// The value is untrusted; cap what goes into the diagnostic.
	constexpr auto max_shown = 64uLL;
	const auto shown = levelData.size() > max_shown ? levelData.substr(0, max_shown) + "..." : levelData;
	record_.slot()->fail(
		ReadError::Kind::eInvalidValue,
		record_.slot()->getState().offset,
		0LL,
		std::format("level data '{}' is not an archive url", shown).c_str()
	);
}
