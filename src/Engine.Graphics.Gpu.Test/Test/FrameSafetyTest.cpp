#include "../pch.h"

/**/

#include <Editor.Assets.Default/GraphicsMaterials/Default.hpp>
#include <Editor.Assets.Default/Meshes/Default.hpp>
#include <Editor.Assets.Default/Textures/Default.hpp>

#include "../Harness/EditorSceneBoot.hpp"
#include "../Harness/HostBuffer.hpp"

import Engine.ACS;
import Engine.Assets.Database;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Components;
import Engine.Graphics.Loader;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene;
import Engine.Graphics.Scene.Model;
import Engine.Render.Scene;
import Engine.Resource;
import Engine.Scene;
import Heliogrim;
import std;

using namespace hg;
using namespace hg::test::gpu;

// Issue #372: a partial upload must not discard pages of the same mip that earlier uploads streamed.
TEST_F(EditorSceneBoot, PartialUploadKeepsEarlierPages) {
	using namespace hg::engine;

	/* Readback needs TRANSFER_SRC on the pooled atlas; the pool is per fixture, so no reset is needed */
	_pool->setExtraImageUsage(vk::ImageUsageFlagBits::eTransferSrc);

	const auto asset = editor::assets::texture::get_default_brand();
	ASSERT_TRUE(asset.has_value());

	auto resource = ResourceManager::get()->loader().loadImmediately<assets::TextureAsset, graphics::TextureResource>(
		static_cast<ptr<assets::TextureAsset>>(asset.value().get()),
		graphics::loader::TextureLoadOptions { graphics::loader::TextureLoadDataFlagBits::eLazyDataLoading }
	);
	ASSERT_NE(resource.get(), nullptr);

	auto* sparse = static_cast<ptr<graphics::SparseTextureView>>(nullptr);
	{
		const auto guard = resource->acquire(resource::ResourceUsageFlag::eRead);
		sparse = const_cast<ptr<graphics::SparseTextureView>>(Cast<graphics::SparseTextureView>(guard.imm()->get()));
	}
	ASSERT_NE(sparse, nullptr);

	const auto granularity = sparse->owner()->granularity();
	ASSERT_GE(sparse->extent().x, 2uL * granularity.x) << "default texture has no second page in mip 0";
	ASSERT_LT(0uL, sparse->owner()->mipTailFirstLod());

	const auto page = [&](const u32 x_) {
		return graphics::cache::TextureSubResource {
			0uL, 0uL, math::uivec3 { x_ * granularity.x, 0uL, 0uL }, math::uivec3 { granularity.x, granularity.y, 1uL }
		};
	};

	/* All of page A (at most 4 bytes per texel) */
	const auto readTexel = [&]() {
		HostBuffer out { device(), static_cast<u64>(granularity.x) * granularity.y * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		std::ranges::fill(out.words(), 0uL);

		auto pool = graphics::CommandPool { device()->graphicsQueue() };
		pool.setup();
		auto cmd = pool.make();
		cmd.begin();

		const auto image = sparse->owner()->vkImage();
		const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
		const auto toSrc = vk::ImageMemoryBarrier {
			vk::AccessFlagBits::eShaderRead, vk::AccessFlagBits::eTransferRead, vk::ImageLayout::eShaderReadOnlyOptimal,
			vk::ImageLayout::eTransferSrcOptimal, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image, range
		};
		const auto toRead = vk::ImageMemoryBarrier {
			vk::AccessFlagBits::eTransferRead, vk::AccessFlagBits::eShaderRead, vk::ImageLayout::eTransferSrcOptimal,
			vk::ImageLayout::eShaderReadOnlyOptimal, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image, range
		};
		cmd.vkCommandBuffer().pipelineBarrier(
			vk::PipelineStageFlagBits::eAllCommands, vk::PipelineStageFlagBits::eTransfer, vk::DependencyFlags(), 0uL, nullptr, 0uL, nullptr, 1uL, &toSrc
		);
		const auto region = vk::BufferImageCopy {
			0uLL, 0uL, 0uL, vk::ImageSubresourceLayers { vk::ImageAspectFlagBits::eColor, 0uL, 0uL, 1uL },
			vk::Offset3D { 0L, 0L, 0L }, vk::Extent3D { granularity.x, granularity.y, 1uL }
		};
		cmd.vkCommandBuffer().copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal, vk::Buffer { out.buffer.buffer }, 1uL, &region);
		cmd.vkCommandBuffer().pipelineBarrier(
			vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eAllCommands, vk::DependencyFlags(), 0uL, nullptr, 0uL, nullptr, 1uL, &toRead
		);
		cmd.end();
		cmd.submitWait();
		device()->graphicsQueue()->vkQueue().waitIdle();
		cmd.release();
		pool.destroy();

		return std::vector<u32> { out.words().begin(), out.words().end() };
	};

	/* Loads one page through the cache controller; the controller records the page, so a repeat would be a no-op */
	std::ignore = _cacheCtrl->markLoadedAsUsed(clone(resource), page(0uL));
	device()->vkDevice().waitIdle();
	const auto alone = readTexel();
	EXPECT_NE(alone, std::vector<u32>(alone.size(), 0uL)) << "page A did not stream any data";

	std::ignore = _cacheCtrl->markLoadedAsUsed(clone(resource), page(1uL));
	device()->vkDevice().waitIdle();
	const auto afterB = readTexel();

	EXPECT_EQ(afterB, alone);
	EXPECT_TRUE(validation().messages().empty());
}

namespace {
	std::atomic<hg::u32> teardownRuns { 0uL };

	// Checks after the fixture's teardown (destroyHeadless) that the retired item ran exactly once.
	class EditorSceneTeardown : public EditorSceneBoot {
	protected:
		void TearDown() override {
			EditorSceneBoot::TearDown();
			EXPECT_EQ(teardownRuns.load(), 1uL) << "retired item did not run exactly once during teardown";
		}
	};
}

// Teardown drains retired GPU data while the factories and the device are still alive.
TEST_F(EditorSceneTeardown, DrainsRetireQueue) {
	using namespace hg::engine;

	teardownRuns.store(0uL);

	graphics::TextureFactory* factory = graphics::TextureFactory::get();
	ASSERT_NE(factory, nullptr);

	device()->graphicsQueue()->retire()->defer(
		[]() {
			EXPECT_NE(graphics::TextureFactory::get(), nullptr) << "retired item ran after the factories went";
			teardownRuns.fetch_add(1uL);
		}
	);
}

// A GPU-carrying resource publishes staged values at extract and retires the old one after its tag completed.
namespace {
	std::atomic<u32> cowFreed { 0u };

	void countFree(ptr<int> value_) {
		delete value_;
		++cowFreed;
	}
}

TEST_F(EditorSceneBoot, CowResourcesPublishAtExtract) {
	using namespace hg::engine;

	auto* const queue = device()->graphicsQueue();
	cowFreed = 0u;

	auto* const first = new int { 1 };
	auto* const next = new int { 2 };
	auto* const cow = new resource::CopyOnWriteResource<int> { queue->retire(), first, &countFree };

	cow->stage(next);
	EXPECT_EQ(cow->peek(), first);

	queue->extract();
	EXPECT_EQ(cow->peek(), next);

	for (auto i = 0; i < 8 && cowFreed < 1u; ++i) {
		device()->vkDevice().waitIdle();
		queue->extract();
	}
	EXPECT_EQ(cowFreed.load(), 1u) << "the replaced value was not freed exactly once";

	delete cow;
	for (auto i = 0; i < 8 && cowFreed < 2u; ++i) {
		device()->vkDevice().waitIdle();
		queue->extract();
	}
	EXPECT_EQ(cowFreed.load(), 2u);
}

// fill reads the values the last extract published and holds no resource guard.
namespace {
	/** The editor's default light, cube and skybox in a render scene; components outlive the system. */
	struct DefaultScene {
		DirectionalLightComponent light { ComponentGuid {}, CachedActorPointer {}, nullptr };
		StaticGeometryComponent cube;
		SkyboxComponent skybox;
		uptr<engine::render::RenderSceneSystem> system = make_uptr<engine::render::RenderSceneSystem>();

		DefaultScene(
			ref<const StaticGeometryAssetHandle> cube_,
			ref<const GraphicsMaterialAssetHandle> brdf_,
			ref<const GraphicsMaterialAssetHandle> sky_
		) :
			cube(ComponentGuid {}, CachedActorPointer {}, nullptr, cube_, AutoArray<ptr<const GraphicsMaterialAssetHandle>> { &brdf_ }),
			skybox(ComponentGuid {}, CachedActorPointer {}, nullptr, clone(cube_), clone(sky_)) {
			system->prepare();
			auto& rss = system->getRegistry();
			rss.addTypeMapping<StaticGeometryComponent, engine::graphics::scene::StaticGeometryModel>();
			rss.addTypeMapping<SkyboxComponent, engine::graphics::SkyboxModel>();
			rss.addTypeMapping<DirectionalLightComponent, engine::graphics::scene::DirectionalLightModel>();
		}

		/** Fiber only. */
		void addAll() {
			const auto addOne = [this](auto& component_) {
				const auto batch = std::array<ptr<SceneComponent>, 1uZ> { std::addressof(component_) };
				system->add(component_.getMetaClass(), batch);
			};
			addOne(light);
			addOne(cube);
			addOne(skybox);
			system->update({});
		}

		/** Destroys the sparse views Resource<T> never deletes, then drops the scene so TearDown validates clean. */
		// shortcut: mirrors EditorSceneTest's teardown, drop once Resource<T> owns its value (#352)
		void teardown(const vk::Device vkDevice) {
			auto materials = Vector<Arc<graphics::MaterialResource>> {};
			system->getRegistry().forEach<graphics::scene::StaticGeometryModel>(
				[&](const auto& model_) {
					if (materials.empty() && model_.material(0uL) != nullptr) {
						materials.push_back(clone(model_.material(0uL)));
					}
				}
			);
			system->getRegistry().forEach<graphics::SkyboxModel>(
				[&](const auto& model_) { materials.push_back(clone(model_.material(0uL))); }
			);

			for (const auto& material : materials) {
				const auto materialGuard = material->acquire(resource::ResourceUsageFlag::eRead);
				const auto slots = materialGuard.imm()->getParameters().size();
				for (auto slot = 0uz; slot < slots; ++slot) {
					const auto& texture = materialGuard.imm()->getParam<smr<graphics::TextureResource>>(graphics::material::ParameterIdentifier { static_cast<u16>(slot) });
					if (texture == nullptr) {
						continue;
					}
					const auto guard = texture->acquire(resource::ResourceUsageFlag::eRead);
					auto* const sparse = const_cast<ptr<graphics::SparseTextureView>>(Cast<graphics::SparseTextureView>(guard.imm()->get()));
					if (sparse != nullptr) {
						if (const auto view = sparse->vkImageView(nullptr, nullptr); view != nullptr) {
							vkDevice.destroyImageView(vk::ImageView { reinterpret_cast<VkImageView>(view) });
						}
					}
				}
			}

			system->clear();
			system->cleanup();
			system.reset();
		}
	};
}

TEST_F(EditorSceneBoot, FillTakesNoResourceGuard) {
	using namespace hg::engine;
	using namespace hg::engine::render::graph;

	const auto cubeQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_cube_guid);
	const auto brdfQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
	const auto skyQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_skybox_guid);
	ASSERT_TRUE(static_cast<bool>(cubeQuery) && static_cast<bool>(brdfQuery) && static_cast<bool>(skyQuery));

	DefaultScene scene { cubeQuery.value, brdfQuery.value, skyQuery.value };
	std::atomic<u32> added { 0uL };
	onFiber([&] { scene.addAll(); ++added; });
	ASSERT_TRUE(eventually(added, 1uL));

	auto geometry = smr<graphics::StaticGeometryResource> {};
	scene.system->getRegistry().forEach<graphics::scene::StaticGeometryModel>(
		[&](const auto& model_) { geometry = clone(model_.geometryResource()); }
	);
	ASSERT_NE(geometry.get(), nullptr);

	auto cubeMaterial = smr<graphics::MaterialResource> {};
	scene.system->getRegistry().forEach<graphics::scene::StaticGeometryModel>(
		[&](const auto& model_) { cubeMaterial = clone(model_.material(0uL)); }
	);
	auto skyMaterial = smr<graphics::MaterialResource> {};
	scene.system->getRegistry().forEach<graphics::SkyboxModel>(
		[&](const auto& model_) { skyMaterial = clone(model_.material(0uL)); }
	);
	ASSERT_NE(cubeMaterial.get(), nullptr);
	ASSERT_NE(skyMaterial.get(), nullptr);
	auto skyTexture = clone(skyMaterial->peek()->getParam<smr<graphics::TextureResource>>(graphics::material::ParameterIdentifier { 0u }));
	ASSERT_NE(skyTexture.get(), nullptr);

	graphics::scene::SceneView view { nullptr, scene.system.get() };
	view.updateProjection(FixedCamera {}.projection);
	view.updateView(math::Location { 0.F, 0.F, -5.F }, math::Rotator {});

	SceneViewSource source { device() };
	ImportMap imports {};
	Settings settings {};
	std::atomic<u32> done { 0uL };

	auto finished = false;
	{
		// the writers are released at scope end even when fill hangs, so the fiber can still finish
		[[maybe_unused]] const auto writer = geometry->acquire(resource::ResourceUsageFlag::eWrite);
		[[maybe_unused]] const auto cubeWriter = cubeMaterial->acquire(resource::ResourceUsageFlag::eWrite);
		[[maybe_unused]] const auto skyWriter = skyMaterial->acquire(resource::ResourceUsageFlag::eWrite);
		[[maybe_unused]] const auto textureWriter = skyTexture->acquire(resource::ResourceUsageFlag::eWrite);
		onFiber([&] { source.fill(targetKey, view, imports, settings); ++done; });
		finished = eventually(done, 1uL);
	}

	// shortcut: a failed run is waited out once more after the release, so the fiber never touches dead locals; a fill hung for another reason hangs the suite
	std::ignore = eventually(done, 1uL);
	EXPECT_TRUE(finished) << "fill waited on the geometry's resource guard";
	device()->vkDevice().waitIdle();
	scene.teardown(device()->vkDevice());
}

TEST_F(EditorSceneBoot, SkyImportSerialFollowsPublishedVersion) {
	using namespace hg::engine;
	using namespace hg::engine::render::graph;
	using Cow = resource::CopyOnWriteResource<graphics::TextureResource::value_type>;

	const auto cubeQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_cube_guid);
	const auto brdfQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
	const auto skyQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_skybox_guid);
	ASSERT_TRUE(static_cast<bool>(cubeQuery) && static_cast<bool>(brdfQuery) && static_cast<bool>(skyQuery));

	DefaultScene scene { cubeQuery.value, brdfQuery.value, skyQuery.value };
	std::atomic<u32> added { 0uL };
	onFiber([&] { scene.addAll(); ++added; });
	ASSERT_TRUE(eventually(added, 1uL));

	auto material = smr<graphics::MaterialResource> {};
	scene.system->getRegistry().forEach<graphics::SkyboxModel>(
		[&](const auto& model_) { material = clone(model_.material(0uL)); }
	);
	ASSERT_NE(material.get(), nullptr);

	/* Slot 0 gets a resource of ours that borrows the sky's view, so a staged value is a fresh cell over the same image and only the version moves. */
	auto original = smr<graphics::TextureResource> {};
	auto* const queue = device()->graphicsQueue();
	auto* cow = static_cast<ptr<Cow>>(nullptr);
	{
		// test-only in-place setParam on a published material: safe because no fill runs yet (T13 rules writers onto a staged copy)
		auto guard = material->acquire(resource::ResourceUsageFlag::eWrite);
		auto& mat = *guard.mut();
		original = clone(mat.getParam<smr<graphics::TextureResource>>(graphics::material::ParameterIdentifier { 0u }));
		ASSERT_NE(original.get(), nullptr);

		cow = new Cow {
			queue->retire(),
			new graphics::TextureResource::value_type(original->peek()->get()),
			[](ptr<graphics::TextureResource::value_type> value_) { delete value_; }
		};
		auto mine = smr<graphics::TextureResource> { make_smr<graphics::TextureResource, Cow>(ptr<Cow> { cow }) };
		const auto name = String { mat.getPrototype()->getParameters()[0uz].getName() };
		ASSERT_TRUE(mat.setParam(name, std::move(mine)));
	}

	graphics::scene::SceneView view { nullptr, scene.system.get() };
	view.updateProjection(FixedCamera {}.projection);
	view.updateView(math::Location { 0.F, 0.F, -5.F }, math::Rotator {});

	SceneViewSource source { device() };
	ImportMap imports {};
	Settings settings {};
	std::atomic<u32> done { 0uL };
	const auto fillOnce = [&] {
		done = 0uL;
		onFiber([&] { source.fill(targetKey, view, imports, settings); ++done; });
		return eventually(done, 1uL);
	};

	ASSERT_TRUE(fillOnce());
	ASSERT_TRUE(imports.contains("skyEnvironment"));
	const auto first = imports["skyEnvironment"].identity;
	ASSERT_TRUE(fillOnce());
	EXPECT_EQ(imports["skyEnvironment"].identity, first) << "nothing published, the serial must hold";

	cow->stage(new graphics::TextureResource::value_type(original->peek()->get()));
	ASSERT_TRUE(fillOnce());
	EXPECT_EQ(imports["skyEnvironment"].identity, first) << "a staged value is not visible before extract";

	queue->extract();
	ASSERT_TRUE(fillOnce());
	const auto second = imports["skyEnvironment"].identity;
	EXPECT_NE(second, first);
	ASSERT_TRUE(fillOnce());
	EXPECT_EQ(imports["skyEnvironment"].identity, second) << "the serial changes once per publish";

	device()->vkDevice().waitIdle();
	scene.teardown(device()->vkDevice());
}

// T10: a released range goes back to the pool and is handed out again.
TEST_F(EditorSceneBoot, ReleasedVertexRangeIsReused) {
	using namespace hg::engine::graphics::pool;

	auto first = _pool->allocateVertexBuffer(VertexBufferAllocation { 4096uLL });
	ASSERT_NE(first, nullptr);
	const auto offset = first->offset();

	_pool->releaseVertexBuffer(std::move(first));
	const auto again = _pool->allocateVertexBuffer(VertexBufferAllocation { 4096uLL });
	ASSERT_NE(again, nullptr);
	EXPECT_EQ(again->offset(), offset);
}

// A too-small released range must not block reuse of a larger one.
TEST_F(EditorSceneBoot, ReleasedRangeBestFitSkipsTooSmall) {
	using namespace hg::engine::graphics::pool;

	auto small = _pool->allocateIndexBuffer(IndexBufferAllocation { 256uLL });
	auto large = _pool->allocateIndexBuffer(IndexBufferAllocation { 1024uLL });
	ASSERT_NE(small, nullptr);
	ASSERT_NE(large, nullptr);
	const auto largeOffset = large->offset();

	_pool->releaseIndexBuffer(std::move(small));
	_pool->releaseIndexBuffer(std::move(large));

	const auto medium = _pool->allocateIndexBuffer(IndexBufferAllocation { 512uLL });
	ASSERT_NE(medium, nullptr);
	EXPECT_EQ(medium->offset(), largeOffset);
}

TEST_F(EditorSceneBoot, SparseRangePooledConcurrentAcquireRelease) {
	using namespace hg::engine::graphics::pool;

	constexpr auto fibers = 4u;
	constexpr auto rounds = 200u;
	constexpr auto ring = 6u;

	std::mutex liveLock;
	std::map<u64, u64> live;
	std::atomic<u32> overlaps { 0u };
	std::atomic<u32> done { 0u };

	for (auto f = 0u; f < fibers; ++f) {
		onFiber(
			[&] {
				std::array<uptr<hg::engine::graphics::SparseBufferView>, ring> views {};

				const auto retire = [&](uptr<hg::engine::graphics::SparseBufferView>& slot_) {
					if (slot_ == nullptr) {
						return;
					}
					{
						std::scoped_lock guard { liveLock };
						live.erase(slot_->offset());
					}
					_pool->releaseIndexBuffer(std::move(slot_));
				};

				for (auto i = 0u; i < rounds; ++i) {
					auto& slot = views[i % ring];
					retire(slot);

					slot = _pool->allocateIndexBuffer(IndexBufferAllocation { 256uLL * (1uLL + (i % 3u)) });
					const auto off = slot->offset();
					const auto end = off + slot->size();
					{
						std::scoped_lock guard { liveLock };
						const auto next = live.lower_bound(off);
						const auto clash = (next != live.end() && next->first < end)
							|| (next != live.begin() && std::prev(next)->second > off);
						if (clash) {
							++overlaps;
						}
						live[off] = end;
					}
				}

				for (auto& slot : views) {
					retire(slot);
				}
				++done;
			}
		);
	}

	ASSERT_TRUE(eventually(done, fibers));
	EXPECT_EQ(overlaps.load(), 0u);
}

TEST_F(EditorSceneBoot, TextureAtlasReleasedWithResource) {
	using namespace hg::engine;

	auto* const queue = device()->graphicsQueue();
	const auto before = _pool->liveSparseTextures();

	auto view = _pool->allocateSparseTexture(
		graphics::SparseTextureBuildPayload {
			.layers = 1uL,
			.extent = math::uivec3 { 16uL, 16uL, 1uL },
			.format = graphics::TextureFormat::eR8G8B8A8Srgb,
			.mipLevels = math::uivec2 { 0uL, 1uL },
			.type = graphics::TextureType::e2d,
			.vkAspect = vk::ImageAspectFlagBits::eColor
		}
	);
	ASSERT_NE(view, nullptr);
	EXPECT_EQ(_pool->liveSparseTextures(), before + 1uLL);

	auto resource = graphics::make_cow_texture_resource(queue->retire(), view.release());
	resource.reset();

	for (auto i = 0; i < 8 && _pool->liveSparseTextures() > before; ++i) {
		device()->vkDevice().waitIdle();
		queue->extract();
	}
	EXPECT_EQ(_pool->liveSparseTextures(), before);
}

// Freeing an older view must not release an atlas a newer view still samples.
TEST_F(EditorSceneBoot, TextureAtlasSurvivesOlderViewFree) {
	using namespace hg::engine;
	using Cow = resource::CopyOnWriteResource<graphics::TextureResource::value_type>;

	auto* const queue = device()->graphicsQueue();
	const auto before = _pool->liveSparseTextures();

	auto view = _pool->allocateSparseTexture(
		graphics::SparseTextureBuildPayload {
			.layers = 1uL,
			.extent = math::uivec3 { 16uL, 16uL, 1uL },
			.format = graphics::TextureFormat::eR8G8B8A8Srgb,
			.mipLevels = math::uivec2 { 0uL, 1uL },
			.type = graphics::TextureType::e2d,
			.vkAspect = vk::ImageAspectFlagBits::eColor
		}
	);
	ASSERT_NE(view, nullptr);
	auto second = view->owner()->makeView({ 0uL, 0uL }, { 0uL, 1uL });
	ASSERT_NE(second, nullptr);

	auto resource = graphics::make_cow_texture_resource(queue->retire(), view.release());
	auto* const cow = dynamic_cast<Cow*>(resource.get());
	ASSERT_NE(cow, nullptr);
	cow->stage(new graphics::TextureResource::value_type(second.release()));

	for (auto i = 0; i < 4; ++i) {
		device()->vkDevice().waitIdle();
		queue->extract();
	}
	EXPECT_EQ(cow->version(), 1uLL);
	EXPECT_EQ(_pool->liveSparseTextures(), before + 1uLL);

	resource.reset();
	for (auto i = 0; i < 8 && _pool->liveSparseTextures() > before; ++i) {
		device()->vkDevice().waitIdle();
		queue->extract();
	}
	EXPECT_EQ(_pool->liveSparseTextures(), before);
}

// liveViews counts makeView results until they die; releaseOwnedTexture frees the atlas only at zero.
TEST_F(EditorSceneBoot, TextureAtlasFreedOnlyAtZeroViews) {
	using namespace hg::engine;

	const auto before = _pool->liveSparseTextures();
	auto view = _pool->allocateSparseTexture(
		graphics::SparseTextureBuildPayload {
			.layers = 1uL,
			.extent = math::uivec3 { 16uL, 16uL, 1uL },
			.format = graphics::TextureFormat::eR8G8B8A8Srgb,
			.mipLevels = math::uivec2 { 0uL, 1uL },
			.type = graphics::TextureType::e2d,
			.vkAspect = vk::ImageAspectFlagBits::eColor
		}
	);
	ASSERT_NE(view, nullptr);
	const auto atlas = view->owner();
	const auto base = atlas->liveViews();
	EXPECT_EQ(base, 1uL);

	auto second = atlas->makeView({ 0uL, 0uL }, { 0uL, 1uL });
	ASSERT_NE(second, nullptr);
	EXPECT_EQ(atlas->liveViews(), base + 1uL);

	second.reset();
	EXPECT_EQ(atlas->liveViews(), base);

	graphics::pool::GlobalResourcePool::releaseOwnedTexture(atlas);
	EXPECT_EQ(_pool->liveSparseTextures(), before + 1uLL);

	view.reset();
	EXPECT_EQ(atlas->liveViews(), 0uL);
	graphics::pool::GlobalResourcePool::releaseOwnedTexture(atlas);
	EXPECT_EQ(_pool->liveSparseTextures(), before);
}

// T11: reloading a mesh publishes a new version on the same resource; the old buffers are freed after the frames that bound them.
TEST_F(EditorSceneBoot, MeshReloadKeepsFramesValid) {
	using namespace hg::engine;
	using namespace hg::engine::render::graph;
	using Cow = resource::CopyOnWriteResource<graphics::StaticGeometryResource::value_type>;

	const auto cubeQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_cube_guid);
	const auto brdfQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
	const auto skyQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_skybox_guid);
	ASSERT_TRUE(static_cast<bool>(cubeQuery) && static_cast<bool>(brdfQuery) && static_cast<bool>(skyQuery));

	DefaultScene scene { cubeQuery.value, brdfQuery.value, skyQuery.value };
	std::atomic<u32> added { 0uL };
	onFiber([&] { scene.addAll(); ++added; });
	ASSERT_TRUE(eventually(added, 1uL));

	auto geometry = smr<graphics::StaticGeometryResource> {};
	scene.system->getRegistry().forEach<graphics::scene::StaticGeometryModel>(
		[&](const auto& model_) { geometry = clone(model_.geometryResource()); }
	);
	ASSERT_NE(geometry.get(), nullptr);
	auto* const cow = dynamic_cast<Cow*>(geometry.get());
	ASSERT_NE(cow, nullptr);

	graphics::scene::SceneView view { nullptr, scene.system.get() };
	view.updateProjection(FixedCamera {}.projection);
	view.updateView(math::Location { 0.F, 0.F, -5.F }, math::Rotator {});

	auto* const queue = device()->graphicsQueue();
	std::atomic<u32> early { 0uL };
	std::atomic<bool> armed { false };
	std::atomic<u64> lastBound { 0uLL };
	queue->retire()->observe(
		[&](const u64, const u64 completed_) {
			if (armed.load() && completed_ < lastBound.load()) {
				++early;
			}
		}
	);
	struct ObserverReset {
		ref<decltype(*queue)> queue_;
		~ObserverReset() { queue_.retire()->observe({}); }
	} observerReset { *queue };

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
			auto frame = 0uLL;
			const auto frames = [&](const u32 count_) {
				for (auto i = 0uL; i < count_; ++i, ++frame) {
					Settings settings {};
					src->fill(targetKey, view, imports, settings);
					if (not pump(renderer, frame, imports, settings, noSync, static_cast<u32>(frame % 2uLL))) {
						return false;
					}
				}
				return true;
			};
			ASSERT_TRUE(frames(4uL));

			const auto versionBefore = cow->version();
			const auto releasedBefore = _pool->releasedRanges();
			armed = true;

			/* Reload through the cache: same identity, a staged value. */
			const auto ref = cubeQuery.value.getAssetRef();
			ASSERT_TRUE(ref.has_value());
			const auto asset = static_cast<ptr<const engine::assets::StaticGeometry>>(std::addressof(*ref));
			const auto base = ResourceManager::get()->loader().selectLoader(engine::assets::StaticGeometry::typeId, nullptr);
			auto* const loader = dynamic_cast<graphics::loader::StaticGeometryLoader*>(base.get());
			ASSERT_NE(loader, nullptr);
			loader->cache.invalidate(editor::assets::meshes::default_cube_guid);

			std::atomic<u32> loaded { 0uL };
			auto reloaded = smr<graphics::StaticGeometryResource> {};
			onFiber([&] { reloaded = ResourceManager::get()->loader().load(asset, nullptr).into<graphics::StaticGeometryResource>(); ++loaded; });
			ASSERT_TRUE(eventually(loaded, 1uL));
			EXPECT_EQ(reloaded.get(), geometry.get()) << "a reload keeps the resource identity";
			EXPECT_EQ(cow->version(), versionBefore) << "nothing is visible before extract";

			ASSERT_TRUE(frames(1uL));
			// The last timeline value reserved by the frame that still bound the old buffers.
			lastBound = queue->timeline().reserved();
			EXPECT_EQ(cow->version(), versionBefore + 1uLL);
			ASSERT_TRUE(frames(3uL));

			device()->vkDevice().waitIdle();
			queue->extract();
			EXPECT_EQ(_pool->releasedRanges(), releasedBefore + 2uLL) << "the old vertex and index ranges were not returned";
			EXPECT_EQ(early.load(), 0u) << "an old buffer was freed before its last frame completed";
			EXPECT_EQ(cache->counters().failures, 0uLL);
			EXPECT_TRUE(validation().messages().empty());
		}
	}

	device()->vkDevice().waitIdle();
	scene.teardown(device()->vkDevice());
}

// T13: a material parameter change is a staged copy; the old material value is freed after the frames that bound it (the old texture itself stays alive, #352).
TEST_F(EditorSceneBoot, MaterialTextureSwapRetiresOldTexture) {
	using namespace hg::engine;
	using namespace hg::engine::render::graph;
	using Cow = resource::CopyOnWriteResource<graphics::MaterialResource::value_type>;

	const auto cubeQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_cube_guid);
	const auto brdfQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
	const auto skyQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_skybox_guid);
	ASSERT_TRUE(static_cast<bool>(cubeQuery) && static_cast<bool>(brdfQuery) && static_cast<bool>(skyQuery));

	DefaultScene scene { cubeQuery.value, brdfQuery.value, skyQuery.value };
	std::atomic<u32> added { 0uL };
	onFiber([&] { scene.addAll(); ++added; });
	ASSERT_TRUE(eventually(added, 1uL));

	auto material = smr<graphics::MaterialResource> {};
	scene.system->getRegistry().forEach<graphics::scene::StaticGeometryModel>(
		[&](const auto& model_) { material = clone(model_.material(0uL)); }
	);
	ASSERT_NE(material.get(), nullptr);
	auto* const cow = dynamic_cast<Cow*>(material.get());
	ASSERT_NE(cow, nullptr);

	auto current = clone(cow->peek()->getParam<smr<graphics::TextureResource>>(graphics::material::ParameterIdentifier { 0u }));
	ASSERT_NE(current.get(), nullptr);
	auto swapped = smr<graphics::TextureResource> {};
	for (const auto& asset : { editor::assets::texture::get_default_diffuse(), editor::assets::texture::get_default_normal(), editor::assets::texture::get_default_roughness() }) {
		if (not asset.has_value()) {
			continue;
		}
		swapped = ResourceManager::get()->loader().loadImmediately<assets::TextureAsset, graphics::TextureResource>(
			static_cast<hg::ptr<assets::TextureAsset>>(asset.value().get()),
			graphics::loader::TextureLoadOptions {}
		);
		if (swapped.get() != nullptr && swapped.get() != current.get()) {
			break;
		}
	}
	ASSERT_NE(swapped.get(), nullptr);
	ASSERT_NE(swapped.get(), current.get());

	graphics::scene::SceneView view { nullptr, scene.system.get() };
	view.updateProjection(FixedCamera {}.projection);
	view.updateView(math::Location { 0.F, 0.F, -5.F }, math::Rotator {});

	auto* const queue = device()->graphicsQueue();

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
			auto frame = 0uLL;
			const auto frames = [&](const u32 count_, ref<const FrameSync> sync_ = noSync) {
				for (auto i = 0uL; i < count_; ++i, ++frame) {
					Settings settings {};
					// tick order: the extract publishes before the fill; pump's own extract then has nothing staged left to publish
					queue->extract();
					src->fill(targetKey, view, imports, settings);
					if (not pump(renderer, frame, imports, settings, sync_, static_cast<u32>(frame % 2uLL))) {
						return false;
					}
				}
				return true;
			};
			ASSERT_TRUE(frames(4uL));
			const auto before = src->textures()->views[0];
			ASSERT_NE(before, 0uLL);

			// the warm-up's own retires run before the held frame
			for (auto i = 0; i < 4; ++i) {
				device()->vkDevice().waitIdle();
				queue->extract();
			}

			// the last frame that binds the old material value stays in flight until released
			auto hold = HostGate { device(), validation() };
			const auto gated = FrameSync { .waits = { hold.semaphore }, .waitStages = {}, .signals = {} };
			ASSERT_TRUE(frames(1uL, gated));

			/* The writer changes a staged copy, never the published value. */
			auto next = cow->peek()->clone();
			ASSERT_NE(next, nullptr);
			const auto name = String { next->getPrototype()->getParameters()[0uz].getName() };
			ASSERT_TRUE(next->setParam(name, smr<graphics::TextureResource> { swapped }));
			cow->stage(next.release());
			swapped.reset();
			EXPECT_EQ(cow->peek()->getParam<smr<graphics::TextureResource>>(graphics::material::ParameterIdentifier { 0u }).get(), current.get())
				<< "staging changed the published value";

			// the old material value holds one reference to the old texture
			const auto baseline = current.ctrlRefs();

			ASSERT_TRUE(frames(1uL));
			queue->extract();
			EXPECT_EQ(current.ctrlRefs(), baseline) << "the old material value was freed while a frame binding it was held";
			EXPECT_NE(src->textures()->views[0], before) << "the fill after the publishing extract reads the new texture";

			hold.release();
			device()->vkDevice().waitIdle();

			// the material's free defers the texture frees, so a nested defer needs further extracts
			for (auto i = 0; i < 4; ++i) {
				device()->vkDevice().waitIdle();
				queue->extract();
			}
			EXPECT_EQ(current.ctrlRefs(), static_cast<decltype(baseline)>(baseline - 1u)) << "the old material value was never retired";
			EXPECT_EQ(cache->counters().failures, 0uLL);
			EXPECT_TRUE(validation().messages().empty());
			// shortcut: the old texture outlives Graphics::destroy like the ones DefaultScene::teardown walks, so its view is taken out (dropping its Device ref) and destroyed by hand; drop with that teardown (#352)
			const auto guard = current->acquire(resource::ResourceUsageFlag::eRead);
			auto* const sparse = const_cast<ptr<graphics::SparseTextureView>>(Cast<graphics::SparseTextureView>(guard.imm()->get()));
			ASSERT_NE(sparse, nullptr);
			device()->vkDevice().destroyImageView(vk::ImageView { reinterpret_cast<VkImageView>(sparse->vkImageView(nullptr, nullptr)) });
		}
	}

	device()->vkDevice().waitIdle();
	scene.teardown(device()->vkDevice());
}

namespace {
	/** Lazily loaded default texture, its sparse atlas and the pages of mip k = tailFirstLod - 1. */
	struct StreamedTexture {
		hg::smr<hg::engine::graphics::TextureResource> resource;
		hg::u32 k = 0uL;
		hg::Vector<hg::engine::graphics::cache::TextureSubResource> pages;
		hg::ptr<hg::engine::graphics::SparseTexture> atlas = nullptr;

		[[nodiscard]] hg::u32 publishedBase() const {
			const auto* const cow = dynamic_cast<const hg::engine::resource::CopyOnWriteResource<hg::engine::graphics::TextureResource::value_type>*>(resource.get());
			return hg::Cast<hg::engine::graphics::SparseTextureView>(cow->peek()->get())->minMipLevel();
		}
	};

	bool loadStreamedTexture(StreamedTexture& out_) {
		using namespace hg::engine;
		// Most defaults are single-mip; the skybox has a tail at mip 5.
		using namespace editor::assets::texture;
		for (const auto& asset : { get_default_skybox() }) {
			if (not asset.has_value()) {
				continue;
			}

			out_.resource = ResourceManager::get()->loader().loadImmediately<assets::TextureAsset, graphics::TextureResource>(
				static_cast<hg::ptr<assets::TextureAsset>>(asset.value().get()),
				graphics::loader::TextureLoadOptions { graphics::loader::TextureLoadDataFlagBits::eLazyDataLoading }
			);
			if (out_.resource.get() == nullptr) {
				continue;
			}
			break;
		}
		if (out_.resource.get() == nullptr) {
			return false;
		}

		const auto* const sparse = hg::Cast<graphics::SparseTextureView>(out_.resource->peek()->get());
		out_.atlas = const_cast<hg::ptr<graphics::SparseTexture>>(sparse->owner().get());
		const auto gran = out_.atlas->granularity();
		out_.k = out_.atlas->mipTailFirstLod() - 1uL;
		const auto ext = hg::math::compMax<hg::u32>(sparse->extent() >> out_.k, hg::math::uivec3 { 1 });
		for (hg::u32 y = 0u; y < ext.y; y += gran.y) {
			for (hg::u32 x = 0u; x < ext.x; x += gran.x) {
				out_.pages.push_back(
					graphics::cache::TextureSubResource {
						0uL, out_.k, hg::math::uivec3 { x, y, 0uL },
						hg::math::uivec3 { std::min<hg::u32>(gran.x, ext.x - x), std::min<hg::u32>(gran.y, ext.y - y), 1uL }
					}
				);
			}
		}
		return not out_.pages.empty();
	}
}

TEST_F(EditorSceneBoot, TextureStreamPublishesResidentMips) {
	using namespace hg::engine;

	StreamedTexture tex {};
	ASSERT_TRUE(loadStreamedTexture(tex));
	ASSERT_LT(0uL, tex.k);
	auto* const queue = device()->graphicsQueue();

	for (const auto& page : tex.pages) {
		std::ignore = _cacheCtrl->markLoadedAsUsed(clone(tex.resource), hg::clone(page));
	}
	device()->vkDevice().waitIdle();

	// The lazy initial view spans [0, max], so the base is below k until the resident range is published.
	EXPECT_NE(tex.publishedBase(), tex.k);
	queue->extract();
	EXPECT_EQ(tex.publishedBase(), tex.k);
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(EditorSceneBoot, TextureEvictRetiresPagesAfterFrames) {
	using namespace hg::engine;

	StreamedTexture tex {};
	ASSERT_TRUE(loadStreamedTexture(tex));
	ASSERT_LT(0uL, tex.k);
	auto* const queue = device()->graphicsQueue();

	for (const auto& page : tex.pages) {
		std::ignore = _cacheCtrl->markLoadedAsUsed(clone(tex.resource), hg::clone(page));
	}
	device()->vkDevice().waitIdle();
	queue->extract();
	ASSERT_EQ(tex.publishedBase(), tex.k);

	// shortcut: no in-flight frame check (needs the render driver with 2 slots pending); upgrade when a driver-backed streaming test exists.
	std::atomic<u32> runs { 0uL };
	queue->retire()->observe([&](const u64, const u64) { ++runs; });
	struct ObserverReset {
		hg::ref<decltype(*queue)> queue_;
		~ObserverReset() { queue_.retire()->observe({}); }
	} observerReset { *queue };

	for (const auto& page : tex.pages) {
		_cacheCtrl->unmark(clone(tex.resource), hg::clone(page));
	}

	auto tailLoaded = false;
	const auto pageLoaded = [&] {
		auto* const view = hg::Cast<graphics::SparseTextureView>(tex.resource->peek()->get());
		auto full = tex.atlas->makeView({ view->baseLayer(), view->baseLayer() }, { tex.k, tex.atlas->maxMipLevel() });
		const auto loaded = std::ranges::any_of(
			full->pages(),
			[&](const auto& p_) { return p_->mipLevel() == tex.k && p_->memory()->state() == graphics::VirtualMemoryPageState::eLoaded; }
		);
		// the mip tail is never evicted: its residency may only be what it was before
		tailLoaded = std::ranges::all_of(
			full->pages(),
			[&](const auto& p_) {
				return p_->mipLevel() < tex.atlas->mipTailFirstLod() || p_->memory()->state() == graphics::VirtualMemoryPageState::eLoaded;
			}
		);
		full.reset();
		// a transient view may have held the last count
		graphics::pool::GlobalResourcePool::releaseOwnedTexture(tex.atlas);
		return loaded;
	};

	std::ignore = pageLoaded();
	const auto tailBefore = tailLoaded;

	queue->extract();
	EXPECT_EQ(tex.publishedBase(), tex.k + 1uL);

	for (auto i = 0; i < 8 && pageLoaded(); ++i) {
		device()->vkDevice().waitIdle();
		queue->extract();
	}
	EXPECT_FALSE(pageLoaded()) << "the evicted pages were never unbound";
	EXPECT_EQ(tailLoaded, tailBefore) << "eviction changed the mip tail residency";
	EXPECT_LT(0uL, runs.load());
	EXPECT_TRUE(validation().messages().empty());
}

// A guard held across publish keeps the wide view visible: the eviction must not unbind mip k until the narrower one is published.
TEST_F(EditorSceneBoot, TextureEvictWaitsForPublish) {
	using namespace hg::engine;

	StreamedTexture tex {};
	ASSERT_TRUE(loadStreamedTexture(tex));
	ASSERT_LT(0uL, tex.k);
	auto* const queue = device()->graphicsQueue();

	for (const auto& page : tex.pages) {
		std::ignore = _cacheCtrl->markLoadedAsUsed(clone(tex.resource), hg::clone(page));
	}
	device()->vkDevice().waitIdle();
	queue->extract();
	ASSERT_EQ(tex.publishedBase(), tex.k);

	// held while publishAll runs, dropped before the first retired item so the hops can take it
	using guard_type = decltype(tex.resource->acquire(resource::ResourceUsageFlag::eWrite));
	std::optional<guard_type> held {};
	queue->retire()->observe([&](const u64, const u64) { held.reset(); });
	struct ObserverReset {
		hg::ref<decltype(*queue)> queue_;
		~ObserverReset() { queue_.retire()->observe({}); }
	} observerReset { *queue };

	for (const auto& page : tex.pages) {
		_cacheCtrl->unmark(clone(tex.resource), hg::clone(page));
	}

	const auto pageLoaded = [&] {
		auto full = tex.atlas->makeView({ 0uL, 0uL }, { tex.k, tex.atlas->maxMipLevel() });
		const auto loaded = std::ranges::any_of(
			full->pages(),
			[&](const auto& p_) { return p_->mipLevel() == tex.k && p_->memory()->state() == graphics::VirtualMemoryPageState::eLoaded; }
		);
		full.reset();
		graphics::pool::GlobalResourcePool::releaseOwnedTexture(tex.atlas);
		return loaded;
	};

	for (auto i = 0; i < 8; ++i) {
		device()->vkDevice().waitIdle();
		held.emplace(tex.resource->acquire(resource::ResourceUsageFlag::eWrite));
		queue->extract();
		held.reset();
		ASSERT_EQ(tex.publishedBase(), tex.k) << "published under a held guard";
		ASSERT_TRUE(pageLoaded()) << "mip k unbound while the published view still covers it";
	}

	for (auto i = 0; i < 8 && pageLoaded(); ++i) {
		device()->vkDevice().waitIdle();
		queue->extract();
	}
	EXPECT_EQ(tex.publishedBase(), tex.k + 1uL);
	EXPECT_FALSE(pageLoaded()) << "the evicted pages were never unbound";
	EXPECT_TRUE(validation().messages().empty());
}

// T14: mesh reloads, a stream-in and evict and material swaps leave nothing deferred behind once the queue is drained.
// Default textures are not compared against their start count: they stay alive through the leaked material prototype wrapper (#352).
TEST_F(EditorSceneBoot, ReplacedDataIsFreedAtTeardown) {
	using namespace hg::engine;
	using namespace hg::engine::render::graph;
	using GeoCow = resource::CopyOnWriteResource<graphics::StaticGeometryResource::value_type>;
	using MatCow = resource::CopyOnWriteResource<graphics::MaterialResource::value_type>;

	const auto cubeQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_cube_guid);
	const auto brdfQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
	const auto skyQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_skybox_guid);
	ASSERT_TRUE(static_cast<bool>(cubeQuery) && static_cast<bool>(brdfQuery) && static_cast<bool>(skyQuery));

	DefaultScene scene { cubeQuery.value, brdfQuery.value, skyQuery.value };
	std::atomic<u32> added { 0uL };
	onFiber([&] { scene.addAll(); ++added; });
	ASSERT_TRUE(eventually(added, 1uL));

	auto geometry = smr<graphics::StaticGeometryResource> {};
	auto material = smr<graphics::MaterialResource> {};
	scene.system->getRegistry().forEach<graphics::scene::StaticGeometryModel>(
		[&](const auto& model_) {
			geometry = clone(model_.geometryResource());
			material = clone(model_.material(0uL));
		}
	);
	auto* const geoCow = dynamic_cast<GeoCow*>(geometry.get());
	auto* const matCow = dynamic_cast<MatCow*>(material.get());
	ASSERT_TRUE(geoCow != nullptr && matCow != nullptr);

	const auto original = clone(matCow->peek()->getParam<smr<graphics::TextureResource>>(graphics::material::ParameterIdentifier { 0u }));
	auto other = smr<graphics::TextureResource> {};
	for (const auto& asset : { editor::assets::texture::get_default_diffuse(), editor::assets::texture::get_default_normal(), editor::assets::texture::get_default_roughness() }) {
		if (not asset.has_value()) {
			continue;
		}
		other = ResourceManager::get()->loader().loadImmediately<assets::TextureAsset, graphics::TextureResource>(
			static_cast<hg::ptr<assets::TextureAsset>>(asset.value().get()),
			graphics::loader::TextureLoadOptions {}
		);
		if (other.get() != nullptr && other.get() != original.get()) {
			break;
		}
	}
	ASSERT_TRUE(original.get() != nullptr && other.get() != nullptr && other.get() != original.get());

	StreamedTexture tex {};
	ASSERT_TRUE(loadStreamedTexture(tex));
	ASSERT_LT(0uL, tex.k);

	graphics::scene::SceneView view { nullptr, scene.system.get() };
	view.updateProjection(FixedCamera {}.projection);
	view.updateView(math::Location { 0.F, 0.F, -5.F }, math::Rotator {});

	auto* const queue = device()->graphicsQueue();
	const auto releasedBefore = _pool->releasedRanges();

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
			auto frame = 0uLL;
			const auto frames = [&](const u32 count_) {
				for (auto i = 0uL; i < count_; ++i, ++frame) {
					Settings settings {};
					src->fill(targetKey, view, imports, settings);
					if (not pump(renderer, frame, imports, settings, noSync, static_cast<u32>(frame % 2uLL))) {
						return false;
					}
				}
				return true;
			};
			ASSERT_TRUE(frames(4uL));

			const auto ref = cubeQuery.value.getAssetRef();
			ASSERT_TRUE(ref.has_value());
			const auto asset = static_cast<ptr<const engine::assets::StaticGeometry>>(std::addressof(*ref));
			const auto base = ResourceManager::get()->loader().selectLoader(engine::assets::StaticGeometry::typeId, nullptr);
			auto* const loader = dynamic_cast<graphics::loader::StaticGeometryLoader*>(base.get());
			ASSERT_NE(loader, nullptr);

			const auto versionStart = geoCow->version();
			for (auto round = 0uL; round < 3uL; ++round) {
				loader->cache.invalidate(editor::assets::meshes::default_cube_guid);
				std::atomic<u32> loaded { 0uL };
				onFiber([&] { std::ignore = ResourceManager::get()->loader().load(asset, nullptr).into<graphics::StaticGeometryResource>(); ++loaded; });
				ASSERT_TRUE(eventually(loaded, 1uL));
				ASSERT_TRUE(frames(3uL));
				EXPECT_EQ(geoCow->version(), versionStart + round + 1uLL) << "reload " << round;
			}

			/* Two swaps: original -> other -> original. */
			for (const auto& texture : { other, original }) {
				auto next = matCow->peek()->clone();
				ASSERT_NE(next, nullptr);
				const auto name = String { next->getPrototype()->getParameters()[0uz].getName() };
				ASSERT_TRUE(next->setParam(name, smr<graphics::TextureResource> { texture }));
				matCow->stage(next.release());
				ASSERT_TRUE(frames(3uL));
			}

			for (const auto& page : tex.pages) {
				std::ignore = _cacheCtrl->markLoadedAsUsed(clone(tex.resource), hg::clone(page));
			}
			device()->vkDevice().waitIdle();
			queue->extract();
			for (const auto& page : tex.pages) {
				_cacheCtrl->unmark(clone(tex.resource), hg::clone(page));
			}

			const auto pageLoaded = [&] {
				auto* const sparse = hg::Cast<graphics::SparseTextureView>(tex.resource->peek()->get());
				auto full = tex.atlas->makeView({ sparse->baseLayer(), sparse->baseLayer() }, { tex.k, tex.atlas->maxMipLevel() });
				const auto loaded = std::ranges::any_of(
					full->pages(),
					[&](const auto& p_) { return p_->mipLevel() == tex.k && p_->memory()->state() == graphics::VirtualMemoryPageState::eLoaded; }
				);
				full.reset();
				graphics::pool::GlobalResourcePool::releaseOwnedTexture(tex.atlas);
				return loaded;
			};
			for (auto i = 0; i < 8 && (i == 0 || pageLoaded()); ++i) {
				device()->vkDevice().waitIdle();
				queue->extract();
			}
			EXPECT_FALSE(pageLoaded()) << "the evicted pages were never unbound";

			// the frees defer further frees, so a nested defer needs further extracts
			for (auto i = 0; i < 4; ++i) {
				device()->vkDevice().waitIdle();
				queue->extract();
			}
			EXPECT_EQ(queue->retire()->ran(), queue->retire()->deferred());
			// the list holds unreused ranges: reloads 2 and 3 reused what 1 and 2 freed, so only the last old pair is left
			EXPECT_EQ(_pool->releasedRanges(), releasedBefore + 2uLL) << "the old vertex and index ranges were not returned and reused";
			EXPECT_EQ(cache->counters().failures, 0uLL);
			EXPECT_TRUE(validation().messages().empty());
		}
	}

	device()->vkDevice().waitIdle();
	scene.teardown(device()->vkDevice());
}

/** Timing only: validation layers distort it and are absent outside Debug. */
class EditorSceneBench :
	public EditorSceneBoot {
protected:
	[[nodiscard]] bool validated() const noexcept override {
		return false;
	}
};

TEST_F(EditorSceneBench, DISABLED_ExtractAndFillCost) {
	using namespace hg::engine;
	using namespace hg::engine::render::graph;

	const auto cubeQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_cube_guid);
	const auto brdfQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
	const auto skyQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_skybox_guid);
	ASSERT_TRUE(static_cast<bool>(cubeQuery) && static_cast<bool>(brdfQuery) && static_cast<bool>(skyQuery));

	DefaultScene scene { cubeQuery.value, brdfQuery.value, skyQuery.value };
	std::atomic<u32> added { 0uL };
	onFiber([&] { scene.addAll(); ++added; });
	ASSERT_TRUE(eventually(added, 1uL));

	graphics::scene::SceneView view { nullptr, scene.system.get() };
	view.updateProjection(FixedCamera {}.projection);
	view.updateView(math::Location { 0.F, 0.F, -5.F }, math::Rotator {});

	SceneViewSource source { device() };
	ImportMap imports {};
	Settings settings {};
	auto* const queue = device()->graphicsQueue();

	using Clock = std::chrono::steady_clock;
	constexpr auto frames = 500uLL;
	std::vector<double> extractUs {};
	std::vector<double> fillUs {};
	const auto us = [](const auto a_, const auto b_) { return std::chrono::duration<double, std::micro>(b_ - a_).count(); };

	for (auto frame = 1uLL; frame <= frames; ++frame) {
		const auto e0 = Clock::now();
		queue->extract();
		const auto e1 = Clock::now();
		extractUs.push_back(us(e0, e1));

		std::atomic<u32> done { 0uL };
		onFiber(
			[&] {
				const auto f0 = Clock::now();
				source.fill(targetKey, view, imports, settings);
				fillUs.push_back(us(f0, Clock::now()));
				++done;
			}
		);
		ASSERT_TRUE(eventually(done, 1uL));
		device()->vkDevice().waitIdle();
	}

	const auto report = [](const char* const name_, std::vector<double>& v_) {
		std::ranges::sort(v_);
		std::println("{}: median {:.1f} us, p95 {:.1f} us", name_, v_[v_.size() / 2uZ], v_[v_.size() * 95uZ / 100uZ]);
	};
	report("extract", extractUs);
	report("fill", fillUs);

	device()->vkDevice().waitIdle();
	scene.teardown(device()->vkDevice());
}
