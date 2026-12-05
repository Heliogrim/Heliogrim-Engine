#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "SceneInputs.hpp"
#include "../Ibl/BrdfIblBlock.hpp"
#include "../Material/FallbackImage.hpp"
#include "../Material/ForwardMaterialPass.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene;
import Engine.Resource;
import std;
#endif

namespace hg::engine::render::graph {
	/** What `SceneViewSource::fill` reads from a scene view: the inputs, the imports and the sky shape they were declared with. */
	struct SceneViewFrame {
		SceneInputs inputs {};
		ImportMap imports {};
		SkyShape sky {};
		MaterialTextures textures {};
	};

	/**
	 * Fills the scene inputs and imports of one frame from a scene view; one instance per renderer, refilled before each frame.
	 * shortcut: two viewports share one source, safe only while RenderTickStage ticks targets one after another and `frame` records synchronously; give each target its own source when targets record in parallel.
	 */
	class SceneViewSource {
	public:
		SceneViewSource() = default;

		/** A source whose sky views are made on `device_` and whose material textures fall back to debug images: magenta albedo, flat normal, AO/roughness/metalness (1, .5, 0). */
		explicit SceneViewSource(sptr<graphics::Device> device_);

	private:
		sptr<graphics::Device> _device;
		/* albedo, normal and arm fallback; none without a device */
		std::array<uptr<FallbackImage>, 3uz> _fallbacks {};
		SceneInputs _inputs {};
		SkyShape _sky {};

		/* mat-static-0..2 of the first drawn material, what `textures()` hands the forward material block */
		MaterialTextures _textures {};

		/* what the draws of `_inputs` point at, kept until the next fill */
		Vector<std::pair<graphics::VertexBufferView, graphics::IndexBufferView>> _buffers;
		/* per target key: the material, geometry and sky texture resources of the previous and the last fill; a fill drops the older set, whose frame the driver retired before recording the previous one (one slot per target) */
		DenseMap<u64, std::pair<Vector<smr<resource::ResourceBase>>, Vector<smr<resource::ResourceBase>>>> _kept;

		/* per target key, per import name (a string literal, so the view stays valid): the handle last imported and its serial, bumped when the handle changes */
		DenseMap<u64, DenseMap<StringView, std::pair<u64, u64>>> _serials;
		/* per target key: the import names of its last fill; the next fill erases those it no longer yields */
		DenseMap<u64, Vector<String>> _imported;
		/* per target key, per sky image: the views the sky and IBL passes sample it through */
		// shortcut: a replaced sky image keeps its views until release(targetKey), fine while no texture is freed; retire them through the frame retire queue (B) once textures are
		DenseMap<u64, DenseMap<VkImage, uptr<ViewCache>>> _skyViews;

	public:
		[[nodiscard]] nmpt<const SceneInputs> inputs() const noexcept;

		/** What the sky and IBL blocks declare `skyEnvironment` from. */
		[[nodiscard]] nmpt<const SkyShape> skyShape() const noexcept;

		/** mat-static-0..2 of the first drawn material; refilled with the inputs. */
		[[nodiscard]] nmpt<const MaterialTextures> textures() const noexcept;

		/** Rebuilds inputs and imports; changes `Settings::hash` when the sky's image shape changed (recompile, design 5.3). */
		void fill(const u64 targetKey_, ref<const graphics::scene::SceneView> view_, ref<ImportMap> imports_, ref<Settings> settings_);

		/** As above from what a scene view yields, for tests without a scene view; the draws of `frame_` must outlive the next fill. */
		void fill(const u64 targetKey_, mref<SceneViewFrame> frame_, ref<ImportMap> imports_, ref<Settings> settings_);

		/** Drops the kept resources, import names and serials of `targetKey_`; its frames must have retired. */
		void release(const u64 targetKey_);

	private:
		[[nodiscard]] u64 serial(const u64 targetKey_, const StringView name_, const u64 handle_);

	public:
		/** The image behind `textures()->fallbacks[index_]`, for readback. */
		[[nodiscard]] vk::Image fallbackImage(const size_t index_) const noexcept {
			return _fallbacks[index_]->image();
		}
	};

	/** "Editor-Viewport-Renderer"-like spec named `name_`: Depth, Sky, BrdfIbl, DirectionalShadow, ForwardMaterial and End over `makeSceneShape()`, filled from the request's scene view. */
	[[nodiscard]] GraphRendererSpec makeSceneViewRendererSpec(
		const StringView name_,
		ref<const ShaderReader> reader_,
		sptr<graphics::Device> device_
	);

	/** As above over the caller's `source_`, so tests can fill it without a scene view. */
	[[nodiscard]] GraphRendererSpec makeSceneViewRendererSpec(
		const StringView name_,
		ref<const ShaderReader> reader_,
		mref<sptr<SceneViewSource>> source_
	);
}
