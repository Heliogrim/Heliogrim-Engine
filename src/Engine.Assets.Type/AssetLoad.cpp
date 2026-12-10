#include "AssetLoad.hpp"

#include <Engine.Common/String/Utf8String.hpp>

#include "Geometry/StaticGeometry.hpp"
#include "Texture/FontAsset.hpp"
#include "Texture/ImageAsset.hpp"
#include "Universe/LevelAsset.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Filesystem;
import Engine.Serialization;
import std;


using namespace hg::engine::assets;
using namespace hg;

Result<void, engine::diag::Diagnostics> engine::assets::checkStoreAllowed(std::span<const nmpt<const Asset>> assets_) {
	diag::Diagnostic refusal = diag::Diagnostic::error(
		serialization::codes::ser("save-refused"),
		"asset holds data this build did not understand; storing would drop it"
	);
	diag::Diagnostic unencodable = diag::Diagnostic::error(
		serialization::codes::ser("save-refused"),
		"asset url has no UTF-8 form; storing would drop it"
	);

	bool refused = false;
	bool lost = false;
	for (const auto asset : assets_) {
		if (asset == nullptr) {
			continue;
		}

		if (asset->carriesUnknownData()) {
			refused = true;
			refusal.addNote("asset " + encodeGuid4228(asset->getAssetGuid()) + ": fields were not understood on load");
		}

		ptr<const Vector<fs::Url>> sources = nullptr;
		if (asset->getTypeId() == FontAsset::typeId) {
			sources = &static_cast<const FontAsset&>(*asset).sources();
		} else if (asset->getTypeId() == ImageAsset::typeId) {
			sources = &static_cast<const ImageAsset&>(*asset).sources();
		} else if (asset->getTypeId() == StaticGeometry::typeId) {
			sources = &static_cast<const StaticGeometry&>(*asset).sources();
		}

		if (asset->getTypeId() == LevelAsset::typeId && not static_cast<const LevelAsset&>(*asset).getLevelData().encode().has_value()) {
			lost = true;
			unencodable.addNote("asset " + encodeGuid4228(asset->getAssetGuid()) + ": the level data url is not valid UTF-8");
		}
		if (sources != nullptr && not std::ranges::all_of(*sources, [](const auto& url_) { return url_.encode().has_value(); })) {
			lost = true;
			unencodable.addNote("asset " + encodeGuid4228(asset->getAssetGuid()) + ": a source url is not valid UTF-8");
		}
	}
	if (not refused && not lost) {
		return {};
	}

	diag::Diagnostics out {};
	if (refused) {
		out.emplace_back(::hg::move(refusal));
	}
	if (lost) {
		out.emplace_back(::hg::move(unencodable));
	}
	return Unexpected<diag::Diagnostics> { ::hg::move(out) };
}

void engine::assets::registerAssetMigrations(ref<serialization::MigrationRegistry> registry_) {
	const serialization::Migration steps[] = {
		{ FontAsset::typeId, 0u, nullptr },
		{ ImageAsset::typeId, 0u, nullptr },
		{ StaticGeometry::typeId, 0u, nullptr }
	};
	registry_.add(steps);
}

String engine::assets::encodeSourceUrl(ref<const fs::Url> url_) {
	const auto text = url_.encode();
	// Callers pre-check with `checkStoreAllowed`; an unencodable url here would silently drop data.
	if (not text.has_value()) {
		::hg::panic("Failed to encode source url: not encodable; callers must precheck via checkStoreAllowed.");
	}

	return toByteString(*text);
}

Opt<fs::Url> engine::assets::hydrateSourceUrl(ref<const serialization::StructScopedSlot> record_, const StringView stored_) {
	using Kind = serialization::ReadError::Kind;

	constexpr auto prefix = "file://"sv;
	if (not stored_.starts_with(prefix) || stored_.size() == prefix.size()) {
		record_.warn(Kind::eInvalidValue, "asset source url does not start with 'file://' or has no path; dropped");
		return None;
	}

	const auto bytes = stored_.substr(prefix.size());

	Opt<Utf8String> text {};
	if (record_.revision() == 0u) {
		auto decoded = fromCp1252(bytes);
		std::ranges::replace(decoded, u8'\\', u8'/');
		text = ::hg::move(decoded);

	} else {
		text = fromByteString(bytes);
	}

	if (not text.has_value()) {
		record_.warn(Kind::eInvalidValue, "asset source url is not valid UTF-8; dropped");
		return None;
	}

	auto path = fs::Path::fromUtf8(*text);
	if (not path.has_value()) {
		record_.warn(Kind::eInvalidValue, "asset source url is not a valid path; dropped");
		return None;
	}

	return SomeVal<fs::Url>("file"sv, ::hg::move(*path));
}
