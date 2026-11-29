#include "SceneView.hpp"

#include "SceneShape.hpp"
#include "../Depth/DepthBlock.hpp"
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
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene;
import Engine.Graphics.Scene.Model;
import Engine.Render.Scene;
import Engine.Resource;
import std;

using namespace hg::engine::render::graph;
using namespace hg;
using namespace std::string_view_literals;

namespace {
	constexpr auto viewportColorFormat = vk::Format::eR16G16B16A16Sfloat;


	/** The plain texture view a material parameter `name_` holds, with its resource; empty when unset or sparse. */
	[[nodiscard]] Opt<std::pair<nmpt<const engine::graphics::TextureView>, smr<engine::graphics::TextureResource>>> materialTexture(
		ref<const engine::graphics::material::Material> material_,
		const std::string_view name_
	);
}

nmpt<const SceneInputs> SceneViewSource::inputs() const noexcept {
	return &_inputs;
}

nmpt<const SkyShape> SceneViewSource::skyShape() const noexcept {
	return &_sky;
}

nmpt<const MaterialTextures> SceneViewSource::textures() const noexcept {
	return &_textures;
}

u64 SceneViewSource::serial(const u64 targetKey_, const StringView name_, const u64 handle_) {
	// shortcut: identity counts handle changes, a recycled handle is missed; switch to the resource's content serial once it has one
	auto& [handle, serial] = _serials[targetKey_][name_];
	if (serial == 0uLL || handle != handle_) {
		handle = handle_;
		++serial;
	}

	return serial;
}

void SceneViewSource::fill(
	const u64 targetKey_,
	ref<const graphics::scene::SceneView> view_,
	ref<ImportMap> imports_,
	ref<Settings> settings_
) {
	auto frame = SceneViewFrame {};
	frame.inputs.view = view_.getViewMatrix();
	frame.inputs.projection = view_.getProjectionMatrix();
	frame.inputs.instanceCount = 0uL;
	// the previous frame may still be in flight, so only the set before it drops
	// shortcut: guards end with the fill (a unique resource's read lock is exclusive, a kept guard deadlocks the next fill) and the kept references only delay destruction; a writer may still change a resource a frame in flight reads, until frames retain GPU payloads and writers copy on write (design issue)
	auto& kept = _kept[targetKey_];
	kept.first = std::move(kept.second);
	kept.second.clear();
	auto& resources = kept.second;

	const auto system = view_.getRenderSceneSystem();
	if (system == nullptr) {
		fill(targetKey_, std::move(frame), imports_, settings_);
		return;
	}

	auto& registry = system->getRegistry();
	// shortcut: a scene without a directional light keeps a zero lightDirection (unlit), seed a default sun once scenes may omit one
	auto sun = ptr<const graphics::scene::DirectionalLightModel> {};
	registry.forEach<graphics::scene::DirectionalLightModel>(
		[&frame, &sun](const graphics::scene::DirectionalLightModel& model_) {
			frame.inputs.lightDirection = model_.getLightDirection();
			sun = std::addressof(model_);
		}
	);

	auto buffers = Vector<std::pair<graphics::VertexBufferView, graphics::IndexBufferView>> {};
	auto instances = Vector<std::pair<u32, EffectRef>> {};
	registry.forEach<graphics::scene::StaticGeometryModel>(
		[&](const graphics::scene::StaticGeometryModel& model_) {
			const auto& geometry = model_.geometryResource();
			const auto material = model_.material(0uL);
			if (geometry == nullptr || material == nullptr) {
				return;
			}

			const auto materialGuard = material->acquire(resource::ResourceUsageFlag::eRead);
			const auto& effects = materialGuard->getPrototype()->getMaterialEffects();
			if (effects.empty()) {
				return;
			}

			if (buffers.empty()) {
				for (auto slot = 0uz; slot < frame.textures.views.size(); ++slot) {
					auto texture = materialTexture(*materialGuard.imm(), std::format("mat-static-{}", slot));
					if (texture.has_value()) {
						frame.textures.views[slot] = reinterpret_cast<u64>(static_cast<VkImageView>(texture->first->owner()->vkView()));
						resources.push_back(smr<resource::ResourceBase> { std::move(texture->second) });
					}
				}
			}

			const auto guard = geometry->acquire(resource::ResourceUsageFlag::eRead);
			const auto& vertices = guard->vertices();
			const auto& indices = guard->indices();
			// shortcut: static vertex stride and u32 indices are fixed, take both from the geometry once it carries a layout (stride OWNER item, StageIr.cpp:526)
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
			resources.push_back(smr<resource::ResourceBase> { clone(material) });
			resources.push_back(smr<resource::ResourceBase> { clone(geometry) });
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
			const auto materialGuard = material->acquire(resource::ResourceUsageFlag::eRead);
			auto texture = materialTexture(*materialGuard.imm(), "mat-static-0"sv);
			if (texture.has_value()) {
				const auto owner = texture->first->owner();
				const auto image = owner->buffer().image();
				frame.sky = SkyShape { graphics::api::vkTranslateFormat(owner->format()), owner->width(), owner->mipLevels() };
				frame.imports.insert_or_assign(
					"skyEnvironment",
					ImportedResource {
						DeviceResource { .image = image, .buffer = vk::Buffer {}, .size = 0uLL },
						serial(targetKey_, "skyEnvironment", reinterpret_cast<u64>(static_cast<VkImage>(image)))
					}
				);
				resources.push_back(smr<resource::ResourceBase> { std::move(texture->second) });
				resources.push_back(smr<resource::ResourceBase> { clone(material) });
			}
		}
	}

	const auto pool = system->getSceneResourcePool();
	if (pool == nullptr) {
		fill(targetKey_, std::move(frame), imports_, settings_);
		return;
	}

	// serial bumps when the pool reallocates its buffer, so the renderer re-imports only then
	const auto buffer = [this, targetKey_](const StringView name_, const vk::Buffer buffer_, const u64 size_) {
		return ImportedResource {
			DeviceResource { .image = vk::Image {}, .buffer = buffer_, .size = size_ },
			serial(targetKey_, name_, reinterpret_cast<u64>(static_cast<VkBuffer>(buffer_)))
		};
	};

	const auto instancePool = pool->staticInstancePool.getPoolView();
	const auto lightPool = pool->lightSourcePool.getPoolView();
	const auto shadowPool = pool->shadowSourcePool.getPoolView();
	frame.imports.emplace("sceneInstances", buffer("sceneInstances", instancePool->vkBuffer(), instancePool->size()));
	frame.imports.emplace("sceneLights", buffer("sceneLights", lightPool->vkBuffer(), lightPool->size()));
	frame.imports.emplace(
		"sceneLightInfo",
		buffer("sceneLightInfo", pool->sceneLightInfoBuffer.buffer, pool->sceneLightInfoBuffer.size)
	);
	frame.imports.emplace("sceneShadows", buffer("sceneShadows", shadowPool->buffer, shadowPool->size));

	/* The sun's cascades, as the legacy TmpDirectionalShadowPass writes them. */
	if (sun != nullptr) {
		const auto& shadowSourcePool = pool->shadowSourcePool;
		static_assert(::hg::meta::drop_ref_t<decltype(shadowSourcePool)>::stride >= sizeof(graphics::GlslDirectionalShadow));
		const auto offset = shadowSourcePool.stride * sun->_sceneShadowIndex;
		if (offset + shadowSourcePool.stride <= shadowPool->size) {
			const auto cascades = graphics::computeDirectionalCascades(
				frame.inputs.view,
				frame.inputs.projection,
				frame.inputs.lightDirection
			);
			shadowPool->map(shadowSourcePool.stride, offset);
			shadowPool->write<graphics::GlslDirectionalShadow>(&cascades, 1uL);
			shadowPool->unmap();
		}
	}

	fill(targetKey_, std::move(frame), imports_, settings_);
}

void SceneViewSource::fill(const u64 targetKey_, mref<SceneViewFrame> frame_, ref<ImportMap> imports_, ref<Settings> settings_) {
	_inputs = std::move(frame_.inputs);
	// compile tasks read the shape concurrently (SkyBlock, BrdfIblBlock declare)
	std::atomic_ref { _sky }.store(frame_.sky);
	_textures = frame_.textures;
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

void SceneViewSource::release(const u64 targetKey_) {
	_kept.erase(targetKey_);
	_imported.erase(targetKey_);
	_serials.erase(targetKey_);
}

GraphRendererSpec hg::engine::render::graph::makeSceneViewRendererSpec(const StringView name_, ref<const ShaderReader> reader_) {
	return makeSceneViewRendererSpec(name_, reader_, make_sptr<SceneViewSource>());
}

GraphRendererSpec hg::engine::render::graph::makeSceneViewRendererSpec(
	const StringView name_,
	ref<const ShaderReader> reader_,
	mref<sptr<SceneViewSource>> source_
) {
	const auto source = std::move(source_);
	const auto blocks = [source, reader = reader_](ref<BlockRegistry> registry_) {
		const auto material = makeBrdfMaterialEffect(reader);
		// shortcut: the target is assumed B8G8R8A8Unorm resting shader-read-only and every draw binds the first material's textures, true for the editor viewport's single-material scenes only; take the target from the request once specs are per target and bind per draw once materials vary
		std::array<uptr<EffectBlock>, 6uz> list {
			make_uptr<DepthBlock>(viewportColorFormat),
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
			make_uptr<ForwardMaterialBlock>(material, source->inputs(), viewportColorFormat, source->textures()),
			make_uptr<EndBlock>(viewportColorFormat, PresentTarget { vk::Format::eB8G8R8A8Unorm, vk::ImageLayout::eShaderReadOnlyOptimal })
		};

		for (auto& block : list) {
			::hg::assertrt(registry_.add(std::move(block)).has_value());
		}
	};

	auto features = FeatureSet {};
	for (const auto name : { "sceneDepth"sv, "sceneSky"sv, "sceneView"sv, "sceneShadow"sv, "sceneMaterial"sv, "present"sv }) {
		features.push_back(feature(name));
	}

	return GraphRendererSpec {
		.name = name_,
		.shape = makeSceneShape(),
		.blocks = blocks,
		.features = std::move(features),
		.inputs = [source](ref<render::FrameRequest> request_, ref<ImportMap> imports_, ref<Settings> settings_, ref<FrameSync>) {
			if (request_.sceneView != nullptr) {
				source->fill(request_.targetKey, *request_.sceneView, imports_, settings_);
			}
		},
		.release = [source](const u64 targetKey_) { source->release(targetKey_); }
	};
}

/**/

namespace {
	/** The plain texture view a material parameter `name_` holds, with its resource; empty when unset or sparse. */
	[[nodiscard]] Opt<std::pair<nmpt<const engine::graphics::TextureView>, smr<engine::graphics::TextureResource>>> materialTexture(
		ref<const engine::graphics::material::Material> material_,
		const std::string_view name_
	) {
		// the nothrow getParam cannot hold the reference it returns, so probe first
		if (not material_.hasParam(name_)) {
			return None;
		}

		const auto& texture = material_.getParam<smr<engine::graphics::TextureResource>>(name_);
		if (texture == nullptr) {
			return None;
		}

		const auto guard = texture->acquire(engine::resource::ResourceUsageFlag::eRead);
		const auto view = Cast<engine::graphics::TextureView>(guard.imm()->get());
		if (view == nullptr || view->owner() == nullptr) {
			return None;
		}

		return std::pair<nmpt<const engine::graphics::TextureView>, smr<engine::graphics::TextureResource>> { view, clone(texture) };
	}
}
