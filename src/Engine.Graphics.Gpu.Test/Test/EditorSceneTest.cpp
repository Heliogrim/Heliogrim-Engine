#include "../pch.h"

/**/

#include <Editor.Assets.Default/GraphicsMaterials/Default.hpp>
#include <Editor.Assets.Default/Meshes/Default.hpp>

#include "../Harness/EditorSceneBoot.hpp"

import Engine.ACS;
import Engine.Assets.Database;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Components;
import Engine.Graphics.Loader;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene;
import Engine.Graphics.Scene.Model;
import Engine.Render.Scene;
import Engine.Resource;
import Engine.Scene;
import Engine.Storage;
import Engine.Storage.Registry;
import Engine.Storage.System;
import Heliogrim;
import std;

using namespace hg;
using namespace hg::test::gpu;

// shortcut: temporary editor-scene test (owner ruling 2026-12-03), moves to the S61 scene-fixture suite (#141)
TEST_F(EditorSceneBoot, LoadsDefaultAssets) {
	const auto assets = Heliogrim::assets();

	const AssetGuid guids[] {
		editor::assets::meshes::default_sphere_guid,
		editor::assets::meshes::default_cube_guid,
		editor::assets::materials::default_brdf_guid,
		editor::assets::materials::default_skybox_guid
	};
	for (const auto& guid : guids) {
		EXPECT_TRUE(assets.contains(guid)) << "missing default asset " << guid.pre;
	}

	/* Sphere mesh through the real loader. */
	const auto sphere = assets.find(editor::assets::meshes::default_sphere_guid);
	ASSERT_EQ(sphere.flags, AssetDatabaseResultType::eSuccess);
	const auto ref = sphere.value.getAssetRef();
	ASSERT_TRUE(ref.has_value());
	const auto geometry = static_cast<ptr<const engine::assets::StaticGeometry>>(std::addressof(*ref));

	auto resource = ResourceManager::get()->loader().load(geometry, nullptr).into<engine::graphics::StaticGeometryResource>();
	ASSERT_NE(resource.get(), nullptr);

	auto guard = resource->acquire(engine::resource::ResourceUsageFlag::eRead);
	const auto* mesh = guard.imm().get();
	ASSERT_NE(mesh, nullptr);
	ASSERT_NE(mesh->vertices().get(), nullptr);
	ASSERT_NE(mesh->indices().get(), nullptr);
	EXPECT_GT(mesh->vertices()->size(), 0uLL);
	EXPECT_GT(mesh->indices()->size(), 0uLL);

	// shortcut: the asset's vertex/index counts are never written by the importer (stay 0), so the max-index check is stage B's readback

	/* Skybox material resolves. */
	const auto skybox = editor::assets::materials::get_default_skybox();
	EXPECT_TRUE(skybox.has_value());
}

TEST_F(EditorSceneBoot, DefaultPackagesOpen) {
	const auto storeSys = engine::StorageModule::get()->getSystem();
	const auto root = std::filesystem::path { HG_TEST_ASSET_ROOT };

	for (const auto* relative : { "textures/default_arm.imp", "models/generic/cube.obj.imp", "models/generic/sphere.obj.imp" }) {
		const auto meta = root / relative;
		auto file = storeSys->requestStorage({ .fileUrl = { clone(engine::storage::FileProjectScheme), engine::fs::Path { meta } } });
		ASSERT_TRUE(file.has_value()) << "no storage for " << relative;

		auto package = storeSys->requestPackage({ .storage = ::hg::move(file).value() });
		EXPECT_TRUE(package.has_value()) << relative << ": "
			<< (package.has_value() ? String {} : package.error().apply([](const auto& error_) { return String { error_.what() }; }));
	}
}

TEST_F(EditorSceneBoot, RendersDefaultScene) {
	using namespace hg::engine;
	using namespace hg::engine::render::graph;

	const auto cubeQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_cube_guid);
	const auto sphereQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_sphere_guid);
	const auto brdfQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
	const auto skyQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_skybox_guid);
	ASSERT_TRUE(static_cast<bool>(cubeQuery) && static_cast<bool>(sphereQuery) && static_cast<bool>(brdfQuery) && static_cast<bool>(skyQuery));

	const auto materials = AutoArray<ptr<const GraphicsMaterialAssetHandle>> { &brdfQuery.value };

	/* Components outlive the system. */
	DirectionalLightComponent light { ComponentGuid {}, CachedActorPointer {}, nullptr };
	light.setLuminance({ 0.74F, 0.67F, 0.71F });
	light.setDirection({ 0.26F, 0.5236F, 0.F });

	StaticGeometryComponent cube { ComponentGuid {}, CachedActorPointer {}, nullptr, cubeQuery.value, materials };
	StaticGeometryComponent sphere { ComponentGuid {}, CachedActorPointer {}, nullptr, sphereQuery.value, materials };

	auto sphereTransform = sphere.getLocalTransform();
	sphereTransform.setLocation(math::Location { 2.F, 0.F, 0.F });
	sphere.setLocalTransform(sphereTransform);

	auto skyHandle = clone(sphereQuery.value);
	auto skyMaterial = clone(skyQuery.value);
	SkyboxComponent skybox { ComponentGuid {}, CachedActorPointer {}, nullptr, ::hg::move(skyHandle), ::hg::move(skyMaterial) };

	auto system = make_uptr<render::RenderSceneSystem>();
	system->prepare();
	auto& rss = system->getRegistry();
	rss.addTypeMapping<StaticGeometryComponent, graphics::scene::StaticGeometryModel>();
	rss.addTypeMapping<SkyboxComponent, graphics::SkyboxModel>();
	rss.addTypeMapping<DirectionalLightComponent, graphics::scene::DirectionalLightModel>();

	const auto addOne = [&](auto& component_) {
		const auto batch = std::array<ptr<SceneComponent>, 1uZ> { std::addressof(component_) };
		system->add(component_.getMetaClass(), batch);
	};
	const auto sync = [&](auto&& adds_) {
		std::atomic<u32> done { 0uL };
		onFiber(
			[&] {
				adds_();
				system->update({});
				++done;
			}
		);
		return eventually(done, 1uL);
	};
	ASSERT_TRUE(sync([&] { addOne(light); addOne(cube); addOne(sphere); }));

	graphics::scene::SceneView view { nullptr, system.get() };
	view.updateProjection(FixedCamera {}.projection);
	view.updateView(math::Location { 0.F, 0.F, -5.F }, math::Rotator {});

	{
		const ShaderReader reader { readShader };
		FlatImage target { device(), { 0.F, 0.F, 0.F, 0.F }, vk::Format::eB8G8R8A8Unorm, sceneSide };
		const auto src = make_sptr<SceneViewSource>(device());
		ImportMap imports {};
		imports.emplace("target", ImportedResource { target.resource, contentSerial() });
		imports["target"].resource.views = target.views.get();

		auto spec = makeSceneViewRendererSpec("Editor-Viewport-Renderer", reader, sptr<SceneViewSource> { src });
		ASSERT_NO_THROW(spec.blocks(registry));
		features = spec.features;

		{
			GraphRenderer renderer { std::move(spec.shape), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
			const auto frameOnce = [&](const u64 frame_, ref<Settings> settings_) {
				src->fill(targetKey, view, imports, settings_);
				return pump(renderer, frame_, imports, settings_);
			};

			/* 1: light, cube and sphere. */
			for (auto frame = 0uLL; frame < 2uLL; ++frame) {
				Settings settings {};
				ASSERT_TRUE(frameOnce(frame, settings));
			}
			device()->vkDevice().waitIdle();
			EXPECT_EQ(renderer.compiles(), 1uLL);
			EXPECT_EQ(cache->counters().failures, 0uLL);
			EXPECT_TRUE(validation().messages().empty());

			/* 2: a skybox recompiles exactly once. */
			ASSERT_TRUE(sync([&] { addOne(skybox); }));
			auto frame = 2uLL;
			const auto deadline = std::chrono::steady_clock::now() + testDeadline;
			auto isReady = false;
			while (not isReady && std::chrono::steady_clock::now() < deadline) {
				Settings settings {};
				ASSERT_TRUE(frameOnce(frame++, settings));
				isReady = renderer.ready(features, settings);
			}
			ASSERT_TRUE(isReady);
			for (auto extra = 0uL; extra < 3uL; ++extra) {
				Settings settings {};
				ASSERT_TRUE(frameOnce(frame++, settings));
			}
			device()->vkDevice().waitIdle();
			std::println("[stage B] compiles {} after {} frames", renderer.compiles(), frame);
			EXPECT_EQ(renderer.compiles(), 2uLL);
			EXPECT_TRUE(imports.contains("skyEnvironment"));
			EXPECT_EQ(cache->counters().failures, 0uLL);
			EXPECT_TRUE(validation().messages().empty());
		}

		/* 3: the sphere's index buffer stays within its vertices. */
		{
			auto resource = smr<graphics::StaticGeometryResource> {};
			system->getRegistry().forEach<graphics::scene::StaticGeometryModel>(
				[&](const auto& model_) {
					if (model_.geometryAsset()->getAssetGuid() == editor::assets::meshes::default_sphere_guid) {
						resource = clone(model_.geometryResource());
					}
				}
			);
			ASSERT_NE(resource.get(), nullptr);

			auto guard = resource->acquire(resource::ResourceUsageFlag::eRead);
			const auto* mesh = guard.imm().get();
			ASSERT_NE(mesh, nullptr);
			const auto& iv = mesh->indices();
			ASSERT_NE(iv.get(), nullptr);
			const auto vertexCount = mesh->vertices()->size() / sizeof(graphics::vertex);
			EXPECT_EQ(mesh->vertices()->size() % sizeof(graphics::vertex), 0uLL);
			EXPECT_EQ(iv->size() % sizeof(u32), 0uLL);

			const auto& vv = mesh->vertices();
			HostBuffer out { device(), iv->size(), VK_BUFFER_USAGE_TRANSFER_DST_BIT };
			HostBuffer vout { device(), vv->size(), VK_BUFFER_USAGE_TRANSFER_DST_BIT };
			auto pool = graphics::CommandPool { device()->graphicsQueue() };
			pool.setup();
			auto cmd = pool.make();
			cmd.begin();
			cmd.vkCommandBuffer().copyBuffer(iv->owner().vkBuffer(), vk::Buffer { out.buffer.buffer }, vk::BufferCopy { iv->offset(), 0uLL, iv->size() });
			cmd.vkCommandBuffer().copyBuffer(vv->owner().vkBuffer(), vk::Buffer { vout.buffer.buffer }, vk::BufferCopy { vv->offset(), 0uLL, vv->size() });
			cmd.end();
			cmd.submitWait();
			device()->graphicsQueue()->vkQueue().waitIdle();
			cmd.release();
			pool.destroy();

			/* every sphere vertex lies on the sphere: an off-sphere position is unbound or overwritten memory */
			{
				const auto bytes = std::as_bytes(vout.words());
				auto lengths = Vector<float> {};
				for (auto v = 0uz; v < vertexCount; ++v) {
					auto position = std::array<float, 3uz> {};
					std::memcpy(position.data(), bytes.data() + v * sizeof(graphics::vertex) + offsetof(graphics::vertex, position), sizeof(position));
					lengths.push_back(std::sqrt(position[0] * position[0] + position[1] * position[1] + position[2] * position[2]));
				}
				auto sorted = lengths;
				std::ranges::sort(sorted);
				const auto radius = sorted[sorted.size() / 2uz];
				auto offSphere = 0uz;
				auto firstOffSphere = vertexCount;
				for (auto v = 0uz; v < vertexCount; ++v) {
					if (not (std::abs(lengths[v] - radius) <= radius * 0.05F)) {
						++offSphere;
						firstOffSphere = std::min(firstOffSphere, v);
					}
				}
				std::println("[stage B] sphere vertices: radius {}, off-sphere {} (first at {})", radius, offSphere, firstOffSphere);
				EXPECT_EQ(offSphere, 0uz);
			}

			const auto words = out.words();
			auto firstOff = words.size();
			auto offCount = 0uz;
			for (auto i = 0uz; i < words.size(); ++i) {
				if (words[i] != i) {
					firstOff = std::min(firstOff, i);
					++offCount;
				}
			}
			std::println(
				"[stage B] sphere: max index {}, vertices {}, indices {}, non-identity {} (first at {}), index offset {}, vertex offset {}, stride {}",
				std::ranges::max(words), vertexCount, words.size(), offCount, firstOff, iv->offset(), mesh->vertices()->offset(), sizeof(graphics::vertex)
			);
			EXPECT_LT(std::ranges::max(out.words()), vertexCount);
		}
	}

	{
		auto materials = Vector<Arc<graphics::MaterialResource>> {};
		system->getRegistry().forEach<graphics::scene::StaticGeometryModel>(
			[&](const auto& model_) {
				if (materials.empty() && model_.material(0uL) != nullptr) {
					materials.push_back(clone(model_.material(0uL)));
				}
			}
		);
		const auto sky = system->getRegistry().find<graphics::SkyboxModel>([](const auto& model_) { return model_.isValid(); });
		ASSERT_TRUE(sky != None);
		materials.push_back(clone(sky->material(0uL)));

		releaseSparseViews(materials, device()->vkDevice());
	}

	system->clear();
	system->cleanup();
	system.reset();
}

/** Skybox-only scene on the editor defaults: waits for the default sky to import, tears the scene down cleanly. */
class SkyShapeCheck :
	public EditorSceneBoot {
protected:
	struct Rig {
		SkyboxComponent skybox;
		uptr<render::RenderSceneSystem> system;
		graphics::scene::SceneView view;
		SceneViewSource source;
		ImportMap imports {};
		Settings settings {};
		smr<graphics::TextureResource> texture {};
	};

	uptr<Rig> rig {};

	/** Builds `rig` with the sky imported and `rig->texture` set; asserts via `HasFatalFailure`. */
	void setUpSky() {
		const auto skyQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_skybox_guid);
		const auto sphereQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_sphere_guid);
		ASSERT_TRUE(static_cast<bool>(skyQuery) && static_cast<bool>(sphereQuery));

		auto skyHandle = clone(sphereQuery.value);
		auto skyMaterial = clone(skyQuery.value);
		auto system = make_uptr<render::RenderSceneSystem>();
		const auto systemPtr = system.get();
		rig = uptr<Rig>(
			new Rig {
				SkyboxComponent { ComponentGuid {}, CachedActorPointer {}, nullptr, ::hg::move(skyHandle), ::hg::move(skyMaterial) },
				::hg::move(system),
				graphics::scene::SceneView { nullptr, systemPtr },
				SceneViewSource { device() }
			}
		);

		rig->system->prepare();
		auto& rss = rig->system->getRegistry();
		rss.addTypeMapping<StaticGeometryComponent, graphics::scene::StaticGeometryModel>();
		rss.addTypeMapping<DirectionalLightComponent, graphics::scene::DirectionalLightModel>();
		rss.addTypeMapping<SkyboxComponent, graphics::SkyboxModel>();
		{
			std::atomic<u32> done { 0uL };
			onFiber(
				[&] {
					const auto batch = std::array<ptr<SceneComponent>, 1uZ> { std::addressof(rig->skybox) };
					rig->system->add(rig->skybox.getMetaClass(), batch);
					rig->system->update({});
					++done;
				}
			);
			ASSERT_TRUE(eventually(done, 1uL));
		}

		rig->view.updateProjection(FixedCamera {}.projection);
		rig->view.updateView(math::Location { 0.F, 0.F, -5.F }, math::Rotator {});

		// the texture streams in; wait until the sky imports
		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		while (not rig->imports.contains("skyEnvironment") && std::chrono::steady_clock::now() < deadline) {
			rig->source.fill(targetKey, rig->view, rig->imports, rig->settings);
			std::this_thread::yield();
		}
		ASSERT_TRUE(rig->imports.contains("skyEnvironment"));

		const auto sky = rss.find<graphics::SkyboxModel>([](const auto& model_) { return model_.isValid(); });
		ASSERT_NE(sky, None);
		const auto material = clone(sky->material(0uL));
		{
			const auto guard = material->acquire(resource::ResourceUsageFlag::eRead);
			rig->texture = guard.imm()->getParam<smr<graphics::TextureResource>>(graphics::material::ParameterIdentifier { 0u });
		}
		ASSERT_NE(rig->texture.get(), nullptr);
	}

	void fillSky() {
		rig->source.fill(targetKey, rig->view, rig->imports, rig->settings);
	}

	/** Frees the original sparse texture's lazily built image view, then the scene. */
	void tearDownSky() {
		device()->vkDevice().waitIdle();
		{
			const auto guard = rig->texture->acquire(resource::ResourceUsageFlag::eRead);
			auto* const sparse = const_cast<ptr<graphics::SparseTextureView>>(Cast<graphics::SparseTextureView>(guard.imm()->get()));
			if (sparse != nullptr) {
				if (const auto imageView = sparse->vkImageView(nullptr, nullptr); imageView != nullptr) {
					device()->vkDevice().destroyImageView(vk::ImageView { reinterpret_cast<VkImageView>(imageView) });
				}
			}
		}
		rig->source.settleUploads();
		rig->system->clear();
		rig->system->cleanup();
		rig.reset();
	}

	/** Swaps the default sky's texture for a `type_` payload of `extent_` and expects the sky import to drop. */
	void expectNoSky(const graphics::TextureType type_, const math::uivec3 extent_) {
		setUpSky();
		if (HasFatalFailure()) {
			return;
		}

		const auto texture = rig->texture;

		const auto factory = graphics::TextureFactory::get();
		auto bad = factory->build(
			graphics::TextureBuildPayload {
				extent_,
				graphics::TextureFormat::eR8G8B8A8Unorm,
				1u,
				type_,
				vk::ImageAspectFlagBits::eColor,
				vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst,
				vk::MemoryPropertyFlagBits::eDeviceLocal,
				vk::SharingMode::eExclusive
			}
		);
		factory->buildView(bad);
		auto badView = bad.makeView(math::uivec2 { 0uL, bad.layer() - 1uL }, math::Extent3u32 { extent_.x, extent_.y, extent_.z }, math::uivec2 { 0uL, 0uL });
		auto* const badRaw = badView.get();

		auto old = texture->swap(mpt<graphics::TextureLikeObject> { badRaw });
		fillSky();
		fillSky();
		EXPECT_FALSE(rig->imports.contains("skyEnvironment"));

		device()->vkDevice().waitIdle();
		// the resource held the view as its payload; take it back before `badView` frees it
		auto taken = texture->swap(::hg::move(old));
		std::ignore = taken.release();
		badView.reset();
		bad.destroy();
		tearDownSky();
	}
};

/** Skybox only: the identity of `skyEnvironment` is the texture resource's content serial, stable across fills, new after a swap. */
TEST_F(SkyShapeCheck, SkyIdentityIsTheContentSerial) {
	setUpSky();
	if (HasFatalFailure()) {
		return;
	}

	const auto texture = rig->texture;

	const auto first = rig->imports.at("skyEnvironment").identity;
	EXPECT_EQ(first, texture->serial());
	EXPECT_NE(first, 0uLL);

	fillSky();
	EXPECT_EQ(rig->imports.at("skyEnvironment").identity, first);

	// swap the payload out and back: same object, new content serial
	auto old = texture->swap(mpt<graphics::TextureLikeObject> {});
	std::ignore = texture->swap(::hg::move(old));
	EXPECT_NE(texture->serial(), first);
	fillSky();
	EXPECT_EQ(rig->imports.at("skyEnvironment").identity, texture->serial());
	EXPECT_NE(rig->imports.at("skyEnvironment").identity, first);

	tearDownSky();
}

/** A sky texture with one layer is not a cube: no import, no sky shape. */
TEST_F(SkyShapeCheck, SkyWithOneLayerRendersNoSky) {
	expectNoSky(graphics::TextureType::e2d, math::uivec3 { 64uL, 64uL, 1uL });
}

/** A six layer sky that is not square is not a cube: no import, no sky shape. */
TEST_F(SkyShapeCheck, SkyNonSquareRendersNoSky) {
	expectNoSky(graphics::TextureType::e2dArray, math::uivec3 { 256uL, 128uL, 6uL });
}

/** A six layer square sky that is not cube-compatible is no cube: no import, no sky shape. */
TEST_F(SkyShapeCheck, SkySquareSixLayerNotCubeRendersNoSky) {
	expectNoSky(graphics::TextureType::e2dArray, math::uivec3 { 256uL, 256uL, 6uL });
}

/** A pool view's generation is drawn at each allocation; the instance pool growing re-keys `sceneInstances`, an untouched pool keeps its identity. */
TEST_F(EditorSceneBoot, PoolIdentityChangesOnRealloc) {
	auto system = make_uptr<render::RenderSceneSystem>();
	system->prepare();
	auto& rss = system->getRegistry();
	rss.addTypeMapping<StaticGeometryComponent, graphics::scene::StaticGeometryModel>();
	rss.addTypeMapping<DirectionalLightComponent, graphics::scene::DirectionalLightModel>();
	rss.addTypeMapping<SkyboxComponent, graphics::SkyboxModel>();
	const auto pool = system->getSceneResourcePool();
	ASSERT_NE(pool, nullptr);
	{
		std::atomic<u32> done { 0uL };
		onFiber([&] { system->update({}); ++done; });
		ASSERT_TRUE(eventually(done, 1uL));
	}

	graphics::scene::SceneView view { nullptr, system.get() };
	view.updateProjection(FixedCamera {}.projection);
	view.updateView(math::Location { 0.F, 0.F, -5.F }, math::Rotator {});

	SceneViewSource source { device() };
	ImportMap imports {};
	Settings settings {};

	source.fill(targetKey, view, imports, settings);
	const auto first = imports.at("sceneInstances").identity;
	const auto lights = imports.at("sceneLights").identity;
	EXPECT_EQ(first, pool->staticInstancePool.getPoolView()->generation());
	EXPECT_NE(first, 0uLL);

	source.fill(targetKey, view, imports, settings);
	EXPECT_EQ(imports.at("sceneInstances").identity, first);

	// past the reserved 128 instances
	std::ignore = pool->staticInstancePool.acquire(4096uL);
	source.fill(targetKey, view, imports, settings);
	EXPECT_NE(imports.at("sceneInstances").identity, first);
	EXPECT_GT(imports.at("sceneInstances").identity, first);
	EXPECT_EQ(imports.at("sceneLights").identity, lights);

	device()->vkDevice().waitIdle();
	source.settleUploads();
	system->clear();
	system->cleanup();
	system.reset();
}

/** A model removed twice before the postprocess releases its pool slot once, so the free list never hands one index to two models. */
TEST_F(EditorSceneBoot, RemovingAModelTwiceReleasesItsSlotOnce) {
	DirectionalLightComponent light { ComponentGuid {}, CachedActorPointer {}, nullptr };

	auto system = make_uptr<render::RenderSceneSystem>();
	system->prepare();
	system->getRegistry().addTypeMapping<DirectionalLightComponent, graphics::scene::DirectionalLightModel>();
	const auto pool = system->getSceneResourcePool();
	ASSERT_NE(pool, nullptr);

	std::atomic<u32> done { 0uL };
	onFiber(
		[&] {
			const auto batch = std::array<ptr<SceneComponent>, 1uZ> { std::addressof(light) };
			const auto removal = std::array<ptr<const SceneComponent>, 1uZ> { std::addressof(light) };
			system->add(light.getMetaClass(), batch);
			system->remove(light.getMetaClass(), removal);
			system->remove(light.getMetaClass(), removal);
			system->clear();
			++done;
		}
	);
	ASSERT_TRUE(eventually(done, 1uL));

	const auto first = pool->lightSourcePool.acquire().instanceIndex;
	const auto second = pool->lightSourcePool.acquire().instanceIndex;
	EXPECT_NE(first, second);

	system->cleanup();
	system.reset();
}

/** The registry-reading fill hands the shadow pass the sun's cascades, and a zeroed block without a sun; the light count follows the pool. */
TEST_F(EditorSceneBoot, SceneViewSourceFillsSunShadow) {
	DirectionalLightComponent light { ComponentGuid {}, CachedActorPointer {}, nullptr };
	light.setLuminance({ 0.74F, 0.67F, 0.71F });
	light.setDirection({ 0.26F, 0.5236F, 0.F });

	auto system = make_uptr<render::RenderSceneSystem>();
	system->prepare();
	auto& rss = system->getRegistry();
	rss.addTypeMapping<StaticGeometryComponent, graphics::scene::StaticGeometryModel>();
	rss.addTypeMapping<SkyboxComponent, graphics::SkyboxModel>();
	rss.addTypeMapping<DirectionalLightComponent, graphics::scene::DirectionalLightModel>();

	graphics::scene::SceneView view { nullptr, system.get() };
	view.updateProjection(FixedCamera {}.projection);
	view.updateView(math::Location { 0.F, 0.F, -5.F }, math::Rotator {});

	SceneViewSource source { device() };
	ImportMap imports {};
	Settings settings {};

	source.fill(targetKey, view, imports, settings);

	const graphics::GlslDirectionalShadow none {};
	EXPECT_EQ(std::memcmp(&source.inputs()->sunShadow, &none, sizeof(none)), 0);
	EXPECT_EQ(source.inputs()->lightInfo.lightCount, 0uL);

	std::atomic<u32> done { 0uL };
	onFiber(
		[&] {
			const auto batch = std::array<ptr<SceneComponent>, 1uZ> { std::addressof(light) };
			system->add(light.getMetaClass(), batch);
			system->update({});
			++done;
		}
	);
	ASSERT_TRUE(eventually(done, 1uL));

	source.fill(targetKey, view, imports, settings);

	const auto& inputs = *source.inputs();
	auto expected = graphics::computeDirectionalCascades(inputs.view, inputs.projection, inputs.lightDirection);
	expected.lightSlot = 0uL;
	EXPECT_EQ(std::memcmp(&inputs.sunShadow, &expected, sizeof(expected)), 0);
	EXPECT_NE(std::memcmp(&inputs.sunShadow, &none, sizeof(none)), 0);
	EXPECT_EQ(inputs.lightInfo.lightCount, 1uL);

	source.settleUploads();
	system->clear();
	system->cleanup();
	system.reset();
}

TEST_F(EditorSceneBoot, TheBrightestKeptLightCastsTheShadows) {
	// in slots 4 to 0; slot 4 is past the four the grid keeps, and blue 8 is darker to the eye than white 3
	const auto luminances = std::array {
		math::fvec3 { 9.F, 9.F, 9.F }, math::fvec3 { 3.F, 3.F, 3.F }, math::fvec3 { 0.F, 0.F, 8.F }, math::fvec3 { 3.F, 3.F, 3.F },
		math::fvec3 { 1.F, 1.F, 1.F }
	};

	auto lights = Vector<DirectionalLightComponent> {};
	lights.reserve(luminances.size());
	auto batch = Vector<ptr<SceneComponent>> {};

	for (const auto& luminance : luminances) {
		auto& light = lights.emplace_back(ComponentGuid {}, CachedActorPointer {}, nullptr);
		light.setLuminance(luminance);
		light.setDirection({ 0.2F * static_cast<float>(lights.size()), 0.F, 0.F });
		batch.push_back(std::addressof(light));
	}

	auto system = make_uptr<render::RenderSceneSystem>();
	system->prepare();
	auto& rss = system->getRegistry();
	rss.addTypeMapping<StaticGeometryComponent, graphics::scene::StaticGeometryModel>();
	rss.addTypeMapping<SkyboxComponent, graphics::SkyboxModel>();
	rss.addTypeMapping<DirectionalLightComponent, graphics::scene::DirectionalLightModel>();

	// the slot released last is handed out first
	auto& pool = system->getSceneResourcePool()->lightSourcePool;
	for (auto slot = 0uz; slot < luminances.size(); ++slot) {
		ASSERT_EQ(pool.acquire().instanceIndex, slot);
	}
	for (auto slot = 0uL; slot < luminances.size(); ++slot) {
		pool.release(slot);
	}

	std::atomic<u32> done { 0uL };
	onFiber(
		[&] {
			system->add(lights.front().getMetaClass(), batch);
			system->update({});
			++done;
		}
	);
	ASSERT_TRUE(eventually(done, 1uL));

	graphics::scene::SceneView view { nullptr, system.get() };
	view.updateProjection(FixedCamera {}.projection);
	view.updateView(math::Location { 0.F, 0.F, -5.F }, math::Rotator {});

	SceneViewSource source { device() };
	ImportMap imports {};
	Settings settings {};
	source.fill(targetKey, view, imports, settings);

	const auto& inputs = *source.inputs();
	const auto expectSun = [&](const u32 slot_, ref<const DirectionalLightComponent> light_) {
		const auto expected = light_.getDirection().rotated(math::vec3_down).normalized();
		EXPECT_EQ(inputs.sunShadow.lightSlot, slot_);
		EXPECT_FLOAT_EQ(inputs.lightDirection.x, expected.x);
		EXPECT_FLOAT_EQ(inputs.lightDirection.y, expected.y);
		EXPECT_FLOAT_EQ(inputs.lightDirection.z, expected.z);
	};
	expectSun(1uL, lights[3uz]);

	// before the postprocess the registry still holds the removed light
	const auto removal = std::array<ptr<const SceneComponent>, 1uz> { std::addressof(lights[3uz]) };
	system->remove(lights.front().getMetaClass(), removal);
	source.fill(targetKey, view, imports, settings);
	expectSun(4uL, lights[0uz]);

	source.settleUploads();
	system->clear();
	system->cleanup();
}
