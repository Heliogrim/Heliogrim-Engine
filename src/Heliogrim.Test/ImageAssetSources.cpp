#include "pch.h"

/**/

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

// The persisted source form is the narrow (ANSI) string until the UTF-8 switch; it must round trip unchanged.
TEST(ImageAssetSources, NonAsciiSourceRoundTrips) {
	ImageAsset source {};
	// 0xE9 is 'e acute' in cp1252.
	const auto original = fs::Url { "file"sv, fs::Path { String { "textures/caf\xE9.png" } } };
	source.addSource(original);

	ImageAsset target {};
	auto archive = BufferArchive {};
	{
		auto structured = StructuredArchive { archive };
		access::Structure<ImageAsset>::serialize(source, structured.insertRootSlot().intoStruct());
	}
	archive.seek(0);
	auto structured = StructuredArchive { archive };
	access::Structure<ImageAsset>::hydrate(structured.getRootSlot().asStruct(), target);

	ASSERT_EQ(target.sources().size(), 1uLL);
	EXPECT_TRUE(target.sources().front().path() == original.path());
}
