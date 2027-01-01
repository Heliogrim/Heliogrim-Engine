#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "EditorSceneBoot.hpp"
#include "SceneTablesUpload.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene.Gpu;
import std;
#endif

namespace hg::test::gpu {
	struct SceneGeometry {
		bool operator==(ref<const SceneGeometry>) const = default;

		u32 triangles = 0u;
		std::array<u32, 2> sections {};
	};

	struct SceneInstance {
		// glm declares no matrix comparison that reaches a module importer
		bool operator==(ref<const SceneInstance> other_) const {
			return world[0] == other_.world[0] && world[1] == other_.world[1] && world[2] == other_.world[2] &&
				world[3] == other_.world[3] && cell == other_.cell && geometry == other_.geometry && isStatic == other_.isStatic;
		}

		math::fmat4 world { 1.F };
		math::ivec3 cell {};
		u32 geometry = 0u;
		bool isStatic = true;
	};

	/** Static instances come first, grouped by cell. */
	struct MillionScene {
		bool operator==(ref<const MillionScene>) const = default;

		Vector<SceneGeometry> geometries;
		Vector<SceneInstance> instances;
	};

	/** Nine static to one dynamic instance in 8 x 8 cells of 256 m; the same arguments give the same scene. */
	[[nodiscard]] MillionScene makeMillionScene(const u64 seed_, const u32 instances_ = 1'000'000u, const u32 geometries_ = 1'000u);

	/**
	 * A million instances on 160,300 equal geometries: 10 % on their own, 60 % on geometries shared by 10 and 30 % on
	 * geometries shared by 1,000.
	 */
	[[nodiscard]] MillionScene makeDecisionMix(const u64 seed_);
}

namespace hg::test {
	class MillionSceneRunner :
		public TableReadback<gpu::EditorSceneBoot> {
	private:
		struct Mesh {
			uptr<engine::graphics::SparseBufferView> indices;
			uptr<engine::graphics::SparseBufferView> vertices;
			engine::graphics::GeometryId geometry {};
		};

	protected:
		Arc<engine::graphics::RetireQueue> _queue;
		uptr<engine::graphics::scene::GpuSceneTables> _tables;
		Vector<Mesh> _meshes;
		gpu::MillionScene _scene;
		Vector<engine::graphics::scene::InstanceId> _ids;
		gpu::Words _words;

		f64 fillMillis = 0.0;
		f64 takeMillis = 0.0;
		u64 uploadedBytes = 0uLL;

	public:
		void TearDown() override;

		/** Fails fatally if a pool allocation or a registration fails. */
		void fill(const u32 instances_, const u32 geometries_);

		/** Equal geometries in a row share the buffers of one mesh. */
		void fill(mref<gpu::MillionScene> scene_);

		void expectScene() const;

	private:
		[[nodiscard]] bool uploadMeshes();
	};
}
