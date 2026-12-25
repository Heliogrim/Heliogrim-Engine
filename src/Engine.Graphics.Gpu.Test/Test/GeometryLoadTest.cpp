#include "../pch.h"

/**/

#include <Editor.Assets.Default/Meshes/Default.hpp>

#include "../Harness/EditorSceneBoot.hpp"

import Engine.Assets.Database;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Loader;
import Engine.Resource;
import Engine.Storage;
import Heliogrim;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::test::gpu;

namespace {
	class GeometryLoad :
		public EditorSceneBoot {
	protected:
		// The ref keeps the asset alive; assert it before `load`.
		[[nodiscard]] auto asset(const auto& guid_) {
			return Heliogrim::assets().find(guid_).value.getAssetRef();
		}

		[[nodiscard]] smr<graphics::StaticGeometryResource> load(const auto& ref_) {
			const auto* const geometry = static_cast<ptr<const assets::StaticGeometry>>(std::addressof(*ref_));
			return ResourceManager::get()->loader().load(geometry, nullptr).into<graphics::StaticGeometryResource>();
		}

		[[nodiscard]] graphics::GeometryId geometryOf(ref<smr<graphics::StaticGeometryResource>> resource_) {
			const auto guard = resource_->acquire(resource::ResourceUsageFlag::eRead);
			return guard.imm()->geometry();
		}

		void expectRegistered(
			ref<smr<graphics::StaticGeometryResource>> resource_,
			const std::string_view model_,
			const u32 indexCount_
		) {
			const auto guard = resource_->acquire(resource::ResourceUsageFlag::eRead);
			const auto* const mesh = guard.imm().get();
			ASSERT_NE(mesh, nullptr);

			const auto id = mesh->geometry();
			ASSERT_NE(id, graphics::GeometryId {});

			auto& tables = _pool->geometryTables();
			const auto entry = tables.entries().read(id.index);
			const auto vertexOffset = static_cast<u32>(mesh->vertices()->offset() / sizeof(graphics::vertex));
			ASSERT_EQ(entry.sectionCount, 1u);
			EXPECT_EQ(entry.payload[1], vertexOffset);

			const auto section = tables.sections().read(entry.payload[0]);
			EXPECT_EQ(section.indexCount, indexCount_);
			EXPECT_EQ(section.firstIndex, static_cast<u32>(mesh->indices()->offset() / sizeof(u32)));
			EXPECT_EQ(section.vertexOffset, static_cast<s32>(vertexOffset));

			auto file = std::ifstream { std::filesystem::path { HG_TEST_ASSET_ROOT } / "models/generic" / model_ };
			ASSERT_TRUE(file.is_open());

			const auto& sphere = entry.header.localSphere;
			auto positions = 0uLL;
			auto line = std::string {};
			while (std::getline(file, line)) {
				if (not line.starts_with("v ")) {
					continue;
				}

				auto stream = std::istringstream { line.substr(2uLL) };
				auto position = math::fvec3 {};
				stream >> position.x >> position.y >> position.z;
				++positions;

				const auto [x, y, z] = std::array { position.x, position.y, position.z };
				const auto& low = entry.localMin;
				const auto& high = entry.localMax;
				EXPECT_GE(x, low.x - 1.0e-4F) << line;
				EXPECT_GE(y, low.y - 1.0e-4F) << line;
				EXPECT_GE(z, low.z - 1.0e-4F) << line;
				EXPECT_LE(x, high.x + 1.0e-4F) << line;
				EXPECT_LE(y, high.y + 1.0e-4F) << line;
				EXPECT_LE(z, high.z + 1.0e-4F) << line;
				EXPECT_LE(std::hypot(x - sphere.x, y - sphere.y, z - sphere.z), sphere.w + 1.0e-4F) << line;
			}
			EXPECT_GT(positions, 0uLL);
		}
	};
}

TEST_F(GeometryLoad, DefaultMeshesRegisterSectionsAndBounds) {
	const auto cubeAsset = asset(editor::assets::meshes::default_cube_guid);
	const auto sphereAsset = asset(editor::assets::meshes::default_sphere_guid);
	ASSERT_TRUE(cubeAsset.has_value());
	ASSERT_TRUE(sphereAsset.has_value());
	auto cube = load(cubeAsset);
	auto sphere = load(sphereAsset);
	ASSERT_NE(cube.get(), nullptr);
	ASSERT_NE(sphere.get(), nullptr);

	expectRegistered(cube, "cube.obj", 36u);
	expectRegistered(sphere, "sphere.obj", 11520u);
	EXPECT_NE(geometryOf(cube), geometryOf(sphere));
}

TEST_F(GeometryLoad, IdIsReusedAfterTheLastRelease) {
	const auto cubeAsset = asset(editor::assets::meshes::default_cube_guid);
	ASSERT_TRUE(cubeAsset.has_value());
	auto cube = load(cubeAsset);
	ASSERT_NE(cube.get(), nullptr);
	const auto first = geometryOf(cube);
	ASSERT_NE(first, graphics::GeometryId {});

	const auto base = ResourceManager::get()->loader().selectLoader(assets::StaticGeometry::typeId, nullptr);
	auto* const loader = Cast<graphics::loader::StaticGeometryLoader>(base.get());
	ASSERT_NE(loader, nullptr);
	loader->cache.invalidate(editor::assets::meshes::default_cube_guid);

	awaitOnFiber([&] { cube = load(cubeAsset); });

	auto* const queue = device()->graphicsQueue();
	device()->vkDevice().waitIdle();
	/* Publish and retire the old value, then release its id. */
	for (auto i = 0u; i < 2u; ++i) {
		queue->extract();
	}

	const auto second = geometryOf(cube);
	EXPECT_NE(second, graphics::GeometryId {});
	EXPECT_NE(second, first);

	const auto sections = std::array { graphics::IndexRange { 0u, 3u } };
	const auto reused = _pool->geometryTables().add(
		{
			.localSphere = math::fvec4 { 0.F },
			.localMin = math::fvec3 { 0.F },
			.localMax = math::fvec3 { 0.F },
			.vertexOffset = 0u,
			.sections = sections
		},
		_pool->poolLimits()
	);
	ASSERT_TRUE(reused.has_value());
	EXPECT_EQ(*reused, first);
}
