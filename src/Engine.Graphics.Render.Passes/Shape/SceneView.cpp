#include "SceneView.hpp"

#include <Engine.Graphics/API/VkTranslate.hpp>
#include <Engine.Graphics/Texture/Texture.hpp>
#include <Engine.Graphics/Texture/TextureResource.hpp>
#include <Engine.Graphics/Texture/TextureView.hpp>

#include "SceneShape.hpp"
#include "TextureViewOf.hpp"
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
import Engine.Graphics.RenderGraph.Device;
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

	/** The image a material texture parameter resolves to, dense or sparse, with the identity of its resource: address and publish count. */
	struct MaterialTexture {
		vk::Image image;
		VkImageView view;
		engine::graphics::TextureFormat format;
		u32 edge;
		u32 mips;
		const void* source;
		u64 version;
	};

	/** The texture in parameter `slot_`, which the shaders read as `mat-static-<slot_>`; empty when unset or not an image view. */
	[[nodiscard]] Opt<MaterialTexture> materialTexture(
		ref<const engine::graphics::material::Material> material_,
		const u16 slot_
	);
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

u64 SceneViewSource::serial(const u64 targetKey_, const StringView name_, const u64 handle_, const u64 version_, const u64 extra_) {
	// shortcut: pool buffers key on the handle alone (no publish count), a recycled handle is missed; give pool buffers a content serial once they have one
	auto& [handle, version, extra, serial] = _serials[targetKey_][name_];
	if (serial == 0uLL || handle != handle_ || version != version_ || extra != extra_) {
		handle = handle_;
		extra = extra_;
		version = version_;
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
			if (texture.has_value()) {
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
						serial(targetKey_, "skyEnvironment", reinterpret_cast<u64>(texture->source), texture->version, reinterpret_cast<u64>(static_cast<VkImage>(image)))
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

	/* The sun's cascades, as the shadow pass computes them. */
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
	for (auto i = 0uz; i < _fallbacks.size(); ++i) {
		_textures.fallbacks[i] = _fallbacks[i] != nullptr ? _fallbacks[i]->view() : 0uLL;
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

void SceneViewSource::release(const u64 targetKey_) {
	_imported.erase(targetKey_);
	_serials.erase(targetKey_);
	_skyViews.erase(targetKey_);
}

GraphRendererSpec hg::engine::render::graph::makeSceneViewRendererSpec(
	const StringView name_,
	ref<const ShaderReader> reader_,
	sptr<graphics::Device> device_
) {
	return makeSceneViewRendererSpec(name_, reader_, make_sptr<SceneViewSource>(device_));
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
	[[nodiscard]] Opt<MaterialTexture> materialTexture(
		ref<const engine::graphics::material::Material> material_,
		const u16 slot_
	) {
		// by slot, not name: the loader maps parameter id N to the shader symbol mat-static-N, names are the asset's ("Albedo", "Texture")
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
		auto mips = 0uL;
		if (const auto view = Cast<engine::graphics::TextureView>(object); view != nullptr && view->owner() != nullptr) {
			const auto owner = view->owner();
			image = owner->buffer().image();
			format = owner->format();
			edge = owner->width();
			mips = owner->mipLevels();
		} else if (const auto sparse = Cast<engine::graphics::SparseTextureView>(object); sparse != nullptr && sparse->owner() != nullptr) {
			/* loaded textures are sparse (TextureTransformer) */
			const auto owner = sparse->owner();
			image = owner->vkImage();
			format = owner->format();
			edge = owner->width();
			mips = owner->mipLevels();
		} else {
			return None;
		}

		// shortcut: a texture that is not copy-on-write reports version 0, so its sky serial follows the address alone; every loader creates copy-on-write textures
		const auto* const cow = dynamic_cast<const engine::resource::CopyOnWriteResource<engine::graphics::TextureResource::value_type>*>(texture.get());
		const auto version = cow != nullptr ? cow->version() : 0uLL;

		// the view is a lazily built cache on the texture, not its content
		const auto view = std::bit_cast<VkImageView>(
			viewOf(
				const_cast<ptr<engine::graphics::TextureLikeObject>>(static_cast<ptr<const engine::graphics::TextureLikeObject>>(object))
			)
		);
		if (view == nullptr) {
			return None;
		}

		return Some(MaterialTexture { image, view, format, static_cast<u32>(edge), static_cast<u32>(mips), texture.get(), version });
	}
}
