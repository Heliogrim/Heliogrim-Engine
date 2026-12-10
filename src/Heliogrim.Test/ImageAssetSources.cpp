#include "pch.h"

/**/

#include <Engine.Assets.Type/AssetLoad.hpp>
#include <Engine.Assets.Type/Texture/ImageAsset.hpp>

import Engine.Common;
import Engine.Filesystem;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;

using namespace hg::engine::serialization;
using namespace hg::engine::resource;
using namespace hg::engine::assets;
using namespace hg;

// The persisted source form is UTF-8 (revision 1); a non-ASCII name must round trip.
TEST(ImageAssetSources, NonAsciiSourceRoundTrips) {
	ImageAsset source {};
	const auto original = fs::Url { "file"sv, *fs::Path::fromUtf8(u8"textures/caf\u00E9.png") };
	source.addSource(original);

	ImageAsset target {};
	MigrationRegistry registry {};
	registerAssetMigrations(registry);
	auto archive = BufferArchive {};
	{
		auto structured = StructuredArchive { archive };
		auto record = structured.insertRootSlot().intoStruct();
		registry.writeRevision(record, ImageAsset::typeId);
		access::Structure<ImageAsset>::serialize(source, ::hg::move(record));
	}
	archive.seek(0);
	auto structured = StructuredArchive { archive };
	access::Structure<ImageAsset>::hydrate(structured.getRootSlot().asStruct(), target);

	ASSERT_EQ(target.sources().size(), 1uLL);
	EXPECT_TRUE(target.sources().front().path() == original.path());
}
