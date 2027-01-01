#include "SceneView.hpp"

#include "SceneShape.hpp"
#include "TextureViewOf.hpp"
#include "../Depth/DepthBlock.hpp"
#include "../Light/LightGridBlock.hpp"
#include "../Light/LightGridMonitor.hpp"
#include "../Material/ForwardMaterialBlock.hpp"
#include "../Present/EndBlock.hpp"
#include "../Shadow/DirectionalShadowBlock.hpp"
#include "../Shadow/DirectionalShadowPass.hpp"
#include "../Sky/SkyBlock.hpp"
#include "../Sky/SkyPass.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Loader;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene;
import Engine.Graphics.Scene.Gpu;
import Engine.Graphics.Scene.Model;
import Engine.Logging;
import Engine.Render.Scene;
import Engine.Resource;
import std;

using namespace hg::engine::render::graph;
using namespace hg;
using namespace std::string_view_literals;

namespace {
	constexpr auto viewportColorFormat = vk::Format::eR16G16B16A16Sfloat;
	constexpr auto dummyTableSize = u64 { 256uLL };
	constexpr auto dummyTableIdentity = u64_max;

	/* one readback per frame, so for debug builds only */
#if defined(_DEBUG) && not defined(NDEBUG)
	constexpr auto readLightCounters = true;
#else
	constexpr auto readLightCounters = false;
#endif

	/** The image a material texture parameter resolves to, dense or sparse, with the content serial of its resource. */
	struct MaterialTexture {
		vk::Image image;
		VkImageView view;
		engine::graphics::TextureFormat format;
		u32 edge;
		u32 mips;
		u32 layers;
		u32 height;
		/** Only a cube-compatible image may get a cube view. */
		bool cubeCompatible;
		/** Content serial of the texture resource. */
		u64 serial;
	};

	/** The texture in parameter `slot_`, which the shaders read as `mat-static-<slot_>`; empty when unset or not an image view. */
	[[nodiscard]] Opt<MaterialTexture> materialTexture(
		ref<const engine::graphics::material::Material> material_,
		const u16 slot_
	);

	[[nodiscard]] nmpt<const engine::graphics::scene::DirectionalLightModel> findSun(ref<engine::render::RenderSceneRegistry> registry_);
}

SceneViewSource::SceneViewSource(sptr<graphics::Device> device_) :
	_device(std::move(device_)) {
	if (_device == nullptr) {
		return;
	}

	const auto colors = std::array {
		std::array { 1.F, 0.F, 1.F, 1.F }, std::array { 0.5F, 0.5F, 1.F, 1.F }, std::array { 1.F, 0.5F, 0.F, 1.F }
	};
	for (auto i = 0uz; i < colors.size(); ++i) {
		_fallbacks[i] = make_uptr<FallbackImage>(_device, vk::ClearColorValue { colors[i] });
	}

	auto dummy = graphics::allocateTableBuffer(_device, dummyTableSize, graphics::TableShape {});
	if (not dummy.has_value()) {
		::hg::panic("The dummy table buffer could not be allocated.");
	}
	_dummy = std::move(*dummy);

	auto pool = graphics::CommandPool { _device->graphicsQueue() };
	pool.setup();
	auto cmd = pool.make();
	cmd.begin();
	cmd.vkCommandBuffer().fillBuffer(vk::Buffer { _dummy.buffer }, 0uLL, dummyTableSize, 0u);
	cmd.end();
	cmd.submitWait();
	cmd.release();
	pool.destroy();
}

SceneViewSource::~SceneViewSource() {
	requeueTables();
	if (_dummy.buffer != nullptr) {
		_device->vkDevice().waitIdle();
		_dummy.destroy();
	}
}

ref<const sptr<engine::graphics::Device>> SceneViewSource::device() const noexcept {
	return _device;
}

nmpt<const SceneInputs> SceneViewSource::inputs() const noexcept {
	return &_inputs;
}

nmpt<SceneTableInputs> SceneViewSource::tables() noexcept {
	return _device != nullptr ? std::addressof(_tables) : nullptr;
}

u32 SceneViewSource::lastDrawnSerial(const RenderTargetKey targetKey_) const {
	const auto target = _targets.find(targetKey_);
	if (
		target != _targets.end() &&
		(_sceneTables == nullptr || (target->second.scene == _sceneTables->id() && target->second.serial != 0u))
	) {
		return target->second.serial;
	}

	return _sceneTables != nullptr ? _tables.scene.serial : 0u;
}

nmpt<const SkyShape> SceneViewSource::skyShape() const noexcept {
	return &_sky;
}

nmpt<const MaterialTextures> SceneViewSource::textures() const noexcept {
	return &_textures;
}

void SceneViewSource::fill(
	const RenderTargetKey targetKey_,
	ref<const graphics::scene::SceneView> view_,
	ref<ImportMap> imports_,
	ref<Settings> settings_
) {
	// GeometryTables refuses a second take, and a direct caller never answers its batch
	requeueTables();

	auto frame = SceneViewFrame {};
	frame.inputs.view = view_.getViewMatrix();
	frame.inputs.projection = view_.getProjectionMatrix();
	frame.inputs.instanceCount = 0uL;
	// peek() reads the values the last extract published, so no guard and nothing to keep alive. Invariant: no extract runs between a fill and its frame's begin().
	// RetireQueue::defer stamps newest = _lastId and a frame begins only in Recording after fill, so an extract in that window tags a dying value below this frame's value and frees it while the GPU reads it.
	// shortcut: that window is not asserted (the fill caller cannot reach the graphics queue's RetireQueue without cross-layer coupling), add a debug open-window counter checked in extract() once it can

	const auto system = view_.getRenderSceneSystem();
	if (system == nullptr) {
		fill(targetKey_, std::move(frame), imports_, settings_);
		return;
	}

	auto& registry = system->getRegistry();
	// a scene without a directional light gets no direct light by design; new levels take their sun from the editor template (add_default_light)
	const auto sun = findSun(registry);
	if (sun != nullptr) {
		frame.inputs.lightDirection = sun->getLightDirection();
	}

	auto buffers = Vector<std::pair<graphics::VertexBufferView, graphics::IndexBufferView>> {};
	auto instances = Vector<std::pair<u32, EffectRef>> {};
	registry.forEach<graphics::scene::StaticGeometryModel>(
		[&](const graphics::scene::StaticGeometryModel& model_) {
			const auto& geometry = model_.geometryResource();
			const auto material = model_.material(0uL);
			if (geometry == nullptr || material == nullptr) {
				return;
			}

			// prototypes are plain unique resources without a writer, so peek() reads them like the published material
			const auto& effects = material->peek()->getPrototype()->getMaterialEffects();
			if (effects.empty()) {
				return;
			}

			if (buffers.empty()) {
				for (auto slot = 0uz; slot < frame.textures.views.size(); ++slot) {
					auto texture = materialTexture(*material->peek(), static_cast<u16>(slot));
					if (texture.has_value()) {
						frame.textures.views[slot] = reinterpret_cast<u64>(texture->view);
					}
				}
			}

			const auto& vertices = geometry->peek()->vertices();
			const auto& indices = geometry->peek()->indices();
			// shortcut: static vertex stride and u32 indices are fixed, take both from the geometry once it carries a layout; the pipeline already takes the stride from this view
			buffers.push_back(
				{
					graphics::VertexBufferView {
						.stride = sizeof(graphics::vertex),
						.size = static_cast<streamsize>(vertices->size()),
						.offset = static_cast<streamoff>(vertices->offset()),
						.buffer = vertices->owner().vkBuffer()
					},
					graphics::IndexBufferView {
						.vertexIndexType = graphics::VertexIndexType::eU32,
						.size = static_cast<streamsize>(indices->size()),
						.offset = static_cast<streamoff>(indices->offset()),
						.buffer = indices->owner().vkBuffer()
					}
				}
			);
			instances.push_back({ static_cast<u32>(model_._sceneInstanceIndex), effects.front().effect });
		}
	);

	_buffers = std::move(buffers);
	for (auto index = 0uz; index < _buffers.size(); ++index) {
		const auto& [vertices, indices] = _buffers[index];
		const auto& [instance, effect] = instances[index];
		frame.inputs.draws.push_back(
			SceneDraw { &vertices, &indices, static_cast<u32>(static_cast<u64>(indices.size) / sizeof(u32)), instance, effect }
		);
		frame.inputs.instanceCount = std::max<u32>(frame.inputs.instanceCount, instance + 1u);
	}

	const auto skybox = registry.find<graphics::SkyboxModel>([](const auto& model_) { return model_.isValid(); });
	if (skybox != None) {
		const auto material = skybox->material(0uL);
		if (material != nullptr) {
			auto texture = materialTexture(*material->peek(), 0u);
			// the cube views and IBL passes need six square faces; non-cube skies are rejected at authoring
			const auto isCube = texture.has_value() && texture->layers == 6u && texture->edge == texture->height && texture->cubeCompatible;
			if (isCube) {
				const auto image = texture->image;
				frame.sky = SkyShape { graphics::api::vkTranslateFormat(texture->format), texture->edge, texture->mips };
				auto& views = _skyViews[targetKey_][static_cast<VkImage>(image)];
				if (views == nullptr && _device != nullptr) {
					const auto extent = math::uivec3 { frame.sky.edge, frame.sky.edge, 1 };
					const auto desc = ImageDesc {
						.format = frame.sky.format,
						.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = extent, .scale = 1.F },
						.layers = 6,
						.mips = frame.sky.mips,
						.samples = vk::SampleCountFlagBits::e1,
						.clear = None,
						.cube = true
					};
					views = make_uptr<ViewCache>(_device, image, desc, TargetExtent { .extent = extent });
				}

				frame.imports.insert_or_assign(
					"skyEnvironment",
					ImportedResource {
						DeviceResource { .image = image, .buffer = vk::Buffer {}, .views = views.get(), .size = 0uLL },
						texture->serial
					}
				);
			}
		}
	}

	const auto pool = system->getSceneResourcePool();
	if (pool == nullptr) {
		fill(targetKey_, std::move(frame), imports_, settings_);
		return;
	}

	// the pool view's generation is redrawn when it reallocates its buffer, so the renderer re-imports only then
	const auto buffer = [](const vk::Buffer buffer_, const u64 size_, const u64 generation_) {
		return ImportedResource {
			DeviceResource { .image = vk::Image {}, .buffer = buffer_, .size = size_ },
			generation_
		};
	};

	// take first, import from the batch's target and size: a grow in between cannot split the ranges from the buffer they are for
	frame.instancePool = std::addressof(pool->staticInstancePool);
	frame.lightPool = std::addressof(pool->lightSourcePool);

	// a throw before the frame is handed over would lose the batches: the driver's `failed` only sees what `fill` stored
	try {
		frame.inputs.instanceUploads = pool->staticInstancePool.takeUploads();
		frame.inputs.lightUploads = pool->lightSourcePool.takeUploads();
		// from the same locked snapshot as the light bytes
		frame.inputs.lightInfo.lightCount = std::min(frame.inputs.lightUploads.liveCount, maxSceneLights);
		if (frame.inputs.lightUploads.liveCount > maxSceneLights && not std::exchange(_tooManyLights, true)) {
			Logger::warn("The scene uses {} light slots, those past {} give no light.", frame.inputs.lightUploads.liveCount, maxSceneLights);
		}
		const auto& instances = frame.inputs.instanceUploads;
		const auto& lights = frame.inputs.lightUploads;
		frame.imports.emplace("sceneInstances", buffer(instances.target, instances.targetSize, instances.generation));
		frame.imports.emplace("sceneLights", buffer(lights.target, lights.targetSize, lights.generation));

		if (sun != nullptr) {
			frame.inputs.sunShadow = graphics::computeDirectionalCascades(frame.inputs.view, frame.inputs.projection, frame.inputs.lightDirection);
			frame.inputs.sunShadow.lightSlot = sun->_sceneLightIndex;
		}

		auto sceneTables = system->getGpuSceneTables();
		auto geometryTables = system->getGeometryTables();
		if (sceneTables != nullptr && geometryTables != nullptr) {
			frame.tables = takeSceneTables(*sceneTables, *geometryTables);
			frame.sceneTables = sceneTables;
			frame.geometryTables = geometryTables;
			importSceneTables(frame.tables, frame.imports);
		}

		fill(targetKey_, std::move(frame), imports_, settings_);
	} catch (...) {
		// handed over or not decides which side holds the table batch
		if (frame.sceneTables != nullptr) {
			requeueSceneTables(*frame.sceneTables, *frame.geometryTables, std::move(frame.tables));

		} else {
			requeueTables();
		}

		pool->staticInstancePool.requeue(std::move(frame.inputs.instanceUploads));
		pool->lightSourcePool.requeue(std::move(frame.inputs.lightUploads));
		throw;
	}
}

void SceneViewSource::fill(const RenderTargetKey targetKey_, mref<SceneViewFrame> frame_, ref<ImportMap> imports_, ref<Settings> settings_) {
	requeueTables();
	_tables = std::move(frame_.tables);
	_sceneTables = std::exchange(frame_.sceneTables, nullptr);
	_geometryTables = std::exchange(frame_.geometryTables, nullptr);
	// before anything can record the batch
	if (
		const auto target = _targets.find(targetKey_);
		_sceneTables != nullptr && target != _targets.end() &&
		target->second.held && target->second.scene == _sceneTables->id()
	) {
		_sceneTables->withhold(_tables.scene);
		_geometryTables->withhold(_tables.geometry);
	}

	_inputs = std::move(frame_.inputs);
	_instancePool = frame_.instancePool;
	_lightPool = frame_.lightPool;
	// compile tasks read the shape concurrently (SkyBlock, BrdfIblBlock declare)
	std::atomic_ref { _sky }.store(frame_.sky);
	_textures = frame_.textures;
	for (auto i = 0uz; i < _fallbacks.size(); ++i) {
		_textures.fallbacks[i] = _fallbacks[i] != nullptr ? _fallbacks[i]->view() : 0uLL;
	}
	// the block declares every table import, so a frame has to supply all of them
	if (_device != nullptr) {
		const auto dummy = ImportedResource {
			DeviceResource { .image = vk::Image {}, .buffer = _dummy.buffer, .size = dummyTableSize },
			dummyTableIdentity
		};
		const auto supply = [&](const StringView name_) {
			frame_.imports.try_emplace(String { name_ }, dummy);
			frame_.imports.try_emplace(String { name_ }.append(tableSourceSuffix), dummy);
		};
		std::ranges::for_each(sceneTableImports, supply);
		std::ranges::for_each(geometryTableImports, supply);
		frame_.imports.try_emplace(String { sceneScatterEntriesImport }, dummy);
	}

	// a sky or pool gone since the last fill must not leave its stale import behind
	auto& imported = _imported[targetKey_];
	for (const auto& name : imported) {
		if (not frame_.imports.contains(name)) {
			imports_.erase(name);
		}
	}

	imported.clear();
	for (auto&& [name, resource] : frame_.imports) {
		imported.push_back(name);
		imports_.insert_or_assign(name, resource);
	}

	// folded into the caller's settings hash, which may carry its own graph-relevant settings
	size_t hash = static_cast<size_t>(settings_.hash);
	hash::hash_combine(hash, static_cast<size_t>(_sky.format));
	hash::hash_combine(hash, static_cast<size_t>(_sky.edge));
	hash::hash_combine(hash, static_cast<size_t>(_sky.mips));
	settings_.hash = hash;
}

void SceneViewSource::requeueUploads() {
	if (_instancePool != nullptr) {
		_instancePool->requeue(std::move(_inputs.instanceUploads));
	}
	if (_lightPool != nullptr) {
		_lightPool->requeue(std::move(_inputs.lightUploads));
	}
	settleUploads();
}

void SceneViewSource::settleUploads() {
	// still open here: the frame neither rendered nor failed
	requeueTables();
	_instancePool = nullptr;
	_lightPool = nullptr;
	_inputs.instanceUploads = {};
	_inputs.lightUploads = {};
}

void SceneViewSource::acceptTables(const RenderTargetKey targetKey_) {
	if (_sceneTables == nullptr) {
		return;
	}

	// inserted while the batch is still open, so a throw here leaves it to be requeued
	auto& target = _targets[targetKey_];
	auto scene = std::exchange(_sceneTables, nullptr);
	auto geometry = std::exchange(_geometryTables, nullptr);
	const auto serial = _tables.scene.serial;
	if (acceptSceneTables(*scene, *geometry, std::move(_tables))) {
		target = TargetTables { .scene = scene->id(), .serial = serial };

	} else {
		if (target.scene != scene->id()) {
			target = TargetTables { .scene = scene->id() };
		}
		target.held = true;
	}
	_tables = {};
}

void SceneViewSource::requeueTables() {
	if (_sceneTables == nullptr) {
		return;
	}

	auto scene = std::exchange(_sceneTables, nullptr);
	auto geometry = std::exchange(_geometryTables, nullptr);
	requeueSceneTables(*scene, *geometry, std::move(_tables));
	_tables = {};
}

void SceneViewSource::release(const RenderTargetKey targetKey_) {
	_targets.erase(targetKey_);
	_imported.erase(targetKey_);
	_skyViews.erase(targetKey_);
}

GraphRendererSpec hg::engine::render::graph::makeSceneViewRendererSpec(
	const StringView name_,
	ref<const ShaderReader> reader_,
	sptr<graphics::Device> device_,
	const LightGridConfig lightGrid_
) {
	return makeSceneViewRendererSpec(name_, reader_, make_sptr<SceneViewSource>(device_), lightGrid_);
}

GraphRendererSpec hg::engine::render::graph::makeSceneViewRendererSpec(
	const StringView name_,
	ref<const ShaderReader> reader_,
	mref<sptr<SceneViewSource>> source_,
	const LightGridConfig lightGrid_
) {
	const auto source = std::move(source_);
	const auto monitor = make_sptr<LightGridMonitor>(source->device(), lightGrid_);
	const auto readCounters = readLightCounters && source->device() != nullptr;
	const auto blocks = [source, reader = reader_, lightGrid = lightGrid_, readCounters](ref<BlockRegistry> registry_) {
		const auto material = makeBrdfMaterialEffect(reader);
		// shortcut: the target is assumed B8G8R8A8Unorm resting shader-read-only and every draw binds the first material's textures, true for the editor viewport's single-material scenes only; take the target from the request once specs are per target and bind per draw once materials vary
		std::array<uptr<EffectBlock>, 7uz> list {
			make_uptr<DepthBlock>(viewportColorFormat, makeSceneScatterEffect(), makeSceneBlockBoundsEffect(), source->tables()),
			make_uptr<SkyBlock>(makeSkyEffect(reader), source->skyShape(), source->inputs(), viewportColorFormat),
			make_uptr<BrdfIblBlock>(
				makeBrdfLutEffect(reader),
				BrdfLutPass::OnRecord {},
				makeBrdfPrefilterEffect(reader),
				makeBrdfIrradianceEffect(reader),
				BrdfCubePass::OnRecord {},
				BrdfCubePass::OnRecord {},
				source->skyShape()
			),
			make_uptr<DirectionalShadowBlock>(makeDirectionalShadowEffect(reader), source->inputs()),
			make_uptr<LightGridBlock>(makeLightGridEffects(), source->inputs(), viewportColorFormat, lightGrid, readCounters),
			make_uptr<ForwardMaterialBlock>(material, source->inputs(), viewportColorFormat, source->textures(), lightGrid),
			make_uptr<EndBlock>(viewportColorFormat, PresentTarget { vk::Format::eB8G8R8A8Unorm, vk::ImageLayout::eShaderReadOnlyOptimal })
		};

		for (auto& block : list) {
			::hg::assertrt(registry_.add(std::move(block)).has_value());
		}
	};

	auto features = FeatureSet {};
	for (const auto name : { "sceneDepth"sv, "sceneSky"sv, "sceneView"sv, "sceneShadow"sv, "sceneLights"sv, "sceneMaterial"sv, "present"sv }) {
		features.push_back(feature(name));
	}

	return GraphRendererSpec {
		.name = name_,
		.shape = makeSceneShape(),
		.blocks = blocks,
		.features = std::move(features),
		.inputs = [source](ref<render::FrameRequest> request_, ref<ImportMap> imports_, ref<Settings> settings_, ref<FrameSync>) {
			// the last frame translated before its `frame` returned; a failure from here on is this frame's
			source->settleUploads();
			if (request_.sceneView != nullptr) {
				source->fill(request_.targetKey, *request_.sceneView, imports_, settings_);
			}
		},
		.release = [source, monitor](const RenderTargetKey targetKey_) {
			source->release(targetKey_);
			monitor->release(targetKey_);
		},
		.failed = [source](const RenderTargetKey) { source->requeueUploads(); },
		.rendered = [source, monitor](const RenderTargetKey targetKey_, ref<const FrameResult> result_) {
			source->acceptTables(targetKey_);
			source->settleUploads();
			monitor->rendered(targetKey_, result_);
		}
	};
}

/**/

namespace {
	[[nodiscard]] Opt<MaterialTexture> materialTexture(
		ref<const engine::graphics::material::Material> material_,
		const u16 slot_
	) {
		// by slot, not name: parameter id N is the slot the forward material block binds as mat-static-N, names are the asset's ("Albedo", "Texture")
		// a slot past the parameters or holding a scalar or vector yields None
		const auto slot = material_.getParam<smr<engine::graphics::TextureResource>>(
			engine::graphics::material::ParameterIdentifier { slot_ },
			::hg::traits::nothrow
		);
		if (slot == None || *slot == nullptr) {
			return None;
		}

		const auto& texture = *slot;

		const auto* const object = texture->peek()->get();

		auto image = vk::Image {};
		auto format = engine::graphics::TextureFormat {};
		auto edge = 0uL;
		auto height = 0uL;
		auto layers = 0uL;
		auto mips = 0uL;
		auto cubeCompatible = false;
		if (const auto view = Cast<engine::graphics::TextureView>(object); view != nullptr && view->owner() != nullptr) {
			const auto owner = view->owner();
			image = owner->buffer().image();
			format = owner->format();
			edge = owner->width();
			height = owner->height();
			layers = owner->layer();
			cubeCompatible = owner->type() == engine::graphics::TextureType::eCube;
			mips = owner->mipLevels();
		} else if (const auto sparse = Cast<engine::graphics::SparseTextureView>(object); sparse != nullptr && sparse->owner() != nullptr) {
			/* loaded textures are sparse (TextureTransformer) */
			const auto owner = sparse->owner();
			image = owner->vkImage();
			format = owner->format();
			edge = owner->width();
			height = owner->height();
			layers = owner->layers();
			cubeCompatible = owner->type() == engine::graphics::TextureType::eCube;
			mips = owner->mipLevels();
		} else {
			return None;
		}

		// the view is a lazily built cache on the texture, not its content
		const auto view = std::bit_cast<VkImageView>(
			viewOf(
				const_cast<ptr<engine::graphics::TextureLikeObject>>(static_cast<ptr<const engine::graphics::TextureLikeObject>>(object))
			)
		);
		if (view == nullptr) {
			return None;
		}

		return Some(
			MaterialTexture {
				.image = image,
				.view = view,
				.format = format,
				.edge = static_cast<u32>(edge),
				.mips = static_cast<u32>(mips),
				.layers = static_cast<u32>(layers),
				.height = static_cast<u32>(height),
				.cubeCompatible = cubeCompatible,
				.serial = texture->serial()
			}
		);
	}

	nmpt<const engine::graphics::scene::DirectionalLightModel> findSun(ref<engine::render::RenderSceneRegistry> registry_) {
		using Light = engine::graphics::scene::DirectionalLightModel;

		auto lights = Vector<nmpt<const Light>> {};
		registry_.forEach<Light>(
			[&lights](const Light& model_) {
				if (not model_.markedAsDeleted() && model_._sceneLightIndex < maxSceneLights) {
					lights.push_back(std::addressof(model_));
				}
			}
		);
		if (lights.empty()) {
			return nullptr;
		}

		// the light grid keeps only the directional lights in the lowest slots
		std::ranges::sort(lights, {}, [](const auto& light_) { return light_->_sceneLightIndex; });
		const auto kept = std::span { lights }.first(std::min<size_t>(lights.size(), maxDirectionalLights));

		const auto brightness = [](const auto& light_) { return light_->getLuminance().dot(math::fvec3 { .2126F, .7152F, .0722F }); };
		return *std::ranges::max_element(kept, {}, brightness);
	}
}
