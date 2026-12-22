#include "SaveLevel.hpp"

#include <Engine.Common/__macro.hpp>

import Engine.ACS;
import Engine.Assets;
import Engine.Assets.System;
import Engine.Diagnostics;
import Engine.IO.Dispatcher;
import Engine.Logging;
import Engine.Storage;
import Engine.Storage.Package;
import Engine.Storage.System;

using namespace hg::editor::scene::actions;
using namespace hg;

/**/

static Result<Arci<engine::assets::LevelAsset>, std::runtime_error> save_level_in_asset(_In_ ref<const engine::core::Level> level_);

/**/

SaveLevel::SaveLevel(mref<Arci<engine::core::Level>> level_) :
	// The delegates are unused: apply() is overridden to report errors.
	DelegateAction([] {}, [] { ::hg::todo_panic(); }),
	_level(::hg::move(level_)),
	_levelAsset() {}

SaveLevel::~SaveLevel() = default;

void SaveLevel::claims(ref<Vector<ActionClaim>> out_) const {
	// Serialization only reads the level; spawns into it must wait.
	if (_level != nullptr) {
		out_.emplace_back(ActionClaim { reinterpret_cast<std::uintptr_t>(_level.get()), ResourceAccessMode::eRead });
		// Saves of one level asset mutate one archive; the key is odd so it never collides with an (aligned) object address key.
		out_.emplace_back(ActionClaim { std::hash<Guid> {}(_level->assetGuid()) | 1uLL, ResourceAccessMode::eReadWrite });
	}
}

/**/

Result<void, std::runtime_error> SaveLevel::apply() {
	setRunning();
	auto result = [this]() -> Result<void, std::runtime_error> {
		if (_level == nullptr) {
			return Unexpected { std::runtime_error { "Cannot save: no level given." } };
		}

		if (const auto allowed = engine::core::checkSaveAllowed(*_level); not allowed.has_value()) {
			return Unexpected {
				std::runtime_error {
					std::format(
						"Refused to save level {}: {}",
						encodeGuid4228(_level->assetGuid()),
						engine::diag::render(allowed.error().front())
					)
				}
			};
		}

		auto saved = save_level_in_asset(*_level);
		if (not saved.has_value()) {
			return Unexpected { ::hg::move(saved.error()) };
		}

		_levelAsset = ::hg::move(saved).value();
		return Expected<void> {};
	}();
	setFinished();
	return result;
}

Result<void, std::runtime_error> SaveLevel::revoke() {
	return Expected<void> {};
}

/**/

static Result<Arci<engine::assets::LevelAsset>, std::runtime_error> save_level_in_asset(_In_ ref<const engine::core::Level> level_) {

	auto engine = engine::Engine::getEngine();
	auto assets = ::hg::engine::Assets::get();
	const auto serial = ::hg::engine::SerializationModule::get();
	auto ssys = ::hg::engine::StorageModule::get()->getSystem();

	/**/

	auto asset = assets->getRegistry()->findAssetByGuid(level_.assetGuid());
	if (asset == None || not IsType<engine::assets::LevelAsset>(**asset)) {
		auto message = std::format("Failed to save level: no level asset is registered for level {}.", encodeGuid4228(level_.assetGuid()));
		IM_CORE_ERRORF("{}", message);
		return Unexpected { std::runtime_error { ::hg::move(message) } };
	}

	auto levelAsset = ::hg::move(asset).value().into<engine::assets::LevelAsset>();
	const auto& dataUrl = levelAsset->getLevelData();
	if (not dataUrl.is<engine::storage::ArchiveUrl>()) {
		auto message = std::format("Failed to save level `{}`: it has no level data archive.", levelAsset->getAssetName());
		IM_CORE_ERRORF("{}", message);
		return Unexpected { std::runtime_error { ::hg::move(message) } };
	}

	auto dataArchive = ssys->findArchive(clone(dataUrl.as<engine::storage::ArchiveUrl>()));
	if (dataArchive == None) {
		auto message = std::format("Failed to save level `{}`: its level data archive is missing.", levelAsset->getAssetName());
		IM_CORE_ERRORF("{}", message);
		return Unexpected { std::runtime_error { ::hg::move(message) } };
	}

	auto saved = ssys->mutate(
		std::move(dataArchive).value(),
		[&level_, serial](auto& archive_) {
			archive_.setType(engine::resource::ArchiveType::eSerializedStructure);
			auto structured = engine::serialization::StructuredArchive { archive_ };
			serial->serialize(level_, structured);
		}
	);
	if (not saved.has_value()) {
		auto message = std::format(
			"Failed to save `{}`: {}.",
			levelAsset->getAssetName(),
			engine::storage::package::describeMutationFailure(saved.error())
		);
		IM_CORE_ERRORF("{}", message);
		return Unexpected { std::runtime_error { ::hg::move(message) } };
	}

	/**/

	IM_DEBUG_LOGF("Saved Level `{}` into asset.", levelAsset->getAssetName());
	return levelAsset;

	const auto& assetUrl = levelAsset->getAssetStorageUrl();
	auto assetArchive = ssys->findArchive(clone(assetUrl.as<engine::storage::ArchiveUrl>()));
	::hg::assertrt(assetArchive != None);

	saved = ssys->mutate(
		std::move(assetArchive).value(),
		[&levelAsset_ = *levelAsset, serial](auto& archive_) {
			archive_.setType(engine::resource::ArchiveType::eSerializedStructure);
			auto structured = engine::serialization::StructuredArchive { archive_ };
			serial->serialize(levelAsset_, structured);
		}
	);
	if (not saved.has_value()) {
		auto message = std::format(
			"Failed to save `{}`: {}.",
			levelAsset->getAssetName(),
			engine::storage::package::describeMutationFailure(saved.error())
		);
		IM_CORE_ERRORF("{}", message);
		return Unexpected { std::runtime_error { ::hg::move(message) } };
	}

	return levelAsset;
}
