#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "SceneInputs.hpp"
#include "SceneTableUpload.hpp"
#include "../Ibl/BrdfIblBlock.hpp"
#include "../Light/LightGridConfig.hpp"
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
		/** The pools `inputs.instanceUploads` and `inputs.lightUploads` were taken from; a failed frame hands them back. */
		nmpt<graphics::SparseInstancePooled<math::mat4>> instancePool {};
		nmpt<graphics::SparseInstancePooled<graphics::GlslLight>> lightPool {};

		/** The open table batch and whom it was taken from; all empty when nothing was taken. */
		SceneTableInputs tables {};
		nmpt<graphics::scene::GpuSceneTables> sceneTables {};
		nmpt<graphics::GeometryTables> geometryTables {};
	};

	/**
	 * Fills the scene inputs and imports of one frame from a scene view; one instance per renderer, refilled before each frame.
	 * shortcut: two viewports share one source, safe only while RenderTickStage ticks targets one after another and `frame` records synchronously; give each target its own source when targets record in parallel.
	 * One geometry batch can be open per device, so the sources of one device fill and answer one after another.
	 * The upload needs a graph with `DepthBlock`; without it every batch is refused and held.
	 */
	class SceneViewSource {
	private:
		struct TargetTables {
			/* `GpuSceneTables::id` of the scene of the last batch; `serial` and `held` count for that scene only */
			u32 scene = 0u;
			/* 0 while the target has not drawn the scene */
			u32 serial = 0u;
			/* its last batch was refused: the next one is withheld, so a compiling pipeline does not get the spawns every frame */
			bool held = false;
		};

	public:
		SceneViewSource() = default;

		/** A source whose sky views are made on `device_` and whose material textures fall back to debug images: magenta albedo, flat normal, AO/roughness/metalness (1, .5, 0). */
		explicit SceneViewSource(sptr<graphics::Device> device_);

		/** Requeues an open table batch: the scene tables must still be alive. */
		~SceneViewSource();

	private:
		sptr<graphics::Device> _device;
		/* albedo, normal and arm fallback; none without a device */
		std::array<uptr<FallbackImage>, 3uz> _fallbacks {};
		/* stands in for every table import a frame does not have; none without a device */
		graphics::Buffer _dummy {};

		SceneInputs _inputs {};
		SkyShape _sky {};
		nmpt<graphics::SparseInstancePooled<math::mat4>> _instancePool {};
		nmpt<graphics::SparseInstancePooled<graphics::GlslLight>> _lightPool {};

		/* the open table batch, non-null pointers while unanswered; the passes read `_tables` by address */
		SceneTableInputs _tables {};
		nmpt<graphics::scene::GpuSceneTables> _sceneTables {};
		nmpt<graphics::GeometryTables> _geometryTables {};

		/* mat-static-0..2 of the first drawn material, what `textures()` hands the forward material block */
		MaterialTextures _textures {};

		/* what the draws of `_inputs` point at, kept until the next fill */
		Vector<std::pair<graphics::VertexBufferView, graphics::IndexBufferView>> _buffers;
		/* per target key: the import names of its last fill; the next fill erases those it no longer yields */
		DenseMap<RenderTargetKey, Vector<String>> _imported;
		/* per target key, per sky image: the views the sky and IBL passes sample it through */
		// shortcut: keyed on the VkImage, so Vulkan handle reuse once T10 frees sparse textures can hand a new image a stale view cache; a replaced sky image also keeps its views until release(targetKey), fine while no texture is freed; retire them through RetireQueue::defer once a replaced sky image is freed
		DenseMap<RenderTargetKey, DenseMap<VkImage, uptr<ViewCache>>> _skyViews;
		/* per target key: the scene it last drew and how far that scene's uploads count for it */
		DenseMap<RenderTargetKey, TargetTables> _targets;
		bool _tooManyLights = false;

	public:
		/** Null when made without one. */
		[[nodiscard]] ref<const sptr<graphics::Device>> device() const noexcept;

		[[nodiscard]] nmpt<const SceneInputs> inputs() const noexcept;

		/** What the scene table upload declares over; null without a device. */
		[[nodiscard]] nmpt<SceneTableInputs> tables() noexcept;

		/**
		 * The upload serial of the last accepted batch drawn into `targetKey_`.
		 * While the open batch is of a scene the target has not drawn (no entry, another scene or a stored 0), its serial,
		 * so no instance counts as moved in the first frame; without an open batch 0 when unknown.
		 */
		[[nodiscard]] u32 lastDrawnSerial(const RenderTargetKey targetKey_) const;

		/** What the sky and IBL blocks declare `skyEnvironment` from. */
		[[nodiscard]] nmpt<const SkyShape> skyShape() const noexcept;

		/** mat-static-0..2 of the first drawn material; refilled with the inputs. */
		[[nodiscard]] nmpt<const MaterialTextures> textures() const noexcept;

		/** Rebuilds inputs and imports; changes `Settings::hash` when the sky's image shape changed (recompile, design 5.3). */
		void fill(const RenderTargetKey targetKey_, ref<const graphics::scene::SceneView> view_, ref<ImportMap> imports_, ref<Settings> settings_);

		/** As above from what a scene view yields, for tests without a scene view; the draws of `frame_` must outlive the next fill. */
		void fill(const RenderTargetKey targetKey_, mref<SceneViewFrame> frame_, ref<ImportMap> imports_, ref<Settings> settings_);

		/** Hands the uploads taken for the frame in flight back to their pools, once; a no-op after `settleUploads`. */
		void requeueUploads();

		/** Forgets the last frame's batches: it translated before its `frame` returned, so a later failure must not requeue it. */
		void settleUploads();

		/**
		 * The frame of `targetKey_` rendered: accepts the open table batch, or requeues it and holds the target if
		 * `scene::scatter` did not run.
		 */
		void acceptTables(const RenderTargetKey targetKey_);

	private:
		/** No-op without an open batch. */
		void requeueTables();

	public:
		/** Drops the import names of `targetKey_`; its frames must have retired. */
		void release(const RenderTargetKey targetKey_);

	public:
		/** The image behind `textures()->fallbacks[index_]`, for readback. */
		[[nodiscard]] vk::Image fallbackImage(const size_t index_) const noexcept {
			return _fallbacks[index_]->image();
		}
	};

	/** "Editor-Viewport-Renderer"-like spec named `name_`: Depth, Sky, BrdfIbl, DirectionalShadow, LightGrid, ForwardMaterial and End over `makeSceneShape()`, filled from the request's scene view. */
	[[nodiscard]] GraphRendererSpec makeSceneViewRendererSpec(
		const StringView name_,
		ref<const ShaderReader> reader_,
		sptr<graphics::Device> device_,
		const LightGridConfig lightGrid_ = {}
	);

	/** As above over the caller's `source_`, so tests can fill it without a scene view. */
	[[nodiscard]] GraphRendererSpec makeSceneViewRendererSpec(
		const StringView name_,
		ref<const ShaderReader> reader_,
		mref<sptr<SceneViewSource>> source_,
		const LightGridConfig lightGrid_ = {}
	);
}
