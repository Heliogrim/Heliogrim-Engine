#pragma once

#include "GeometryModel.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets.Type;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Loader;
import Engine.Graphics.Scene.Gpu;
import Engine.Resource;
#endif

namespace hg::engine::graphics::scene {
	class StaticGeometryModel final :
		public InheritMeta<StaticGeometryModel, GeometryModel> {
	public:
		using this_type = StaticGeometryModel;

		inline constexpr static type_id typeId { "StaticGeometryModel"_typeId };

	public:
		StaticGeometryModel(const ptr<SceneComponent> owner_);

		StaticGeometryModel(mref<this_type>) noexcept = default;

		~StaticGeometryModel() override;

	public:
		ref<this_type> operator=(mref<this_type>) noexcept = default;

	private:
		void tidy();

	public:
		void create(const ptr<render::RenderSceneSystem> system_) override;

		void update(const ptr<render::RenderSceneSystem> system_) override;

		void destroy(const ptr<render::RenderSceneSystem> system_) override;

	public:
		void capture(nmpt<render::MeshCaptureInterface> mci_) const noexcept override;

	private:
	public:
		u32 _sceneInstanceIndex;

	private:
		ptr<const assets::StaticGeometry> _staticGeometryAsset = nullptr;
		smr<StaticGeometryResource> _staticGeometryResource;

		Opt<InstanceId> _gpuInstance;
		/** Last geometry seen; keeps a failed allocation from being retried every update. */
		GeometryId _gpuGeometry {};

	private:
		void writeGpuInstance(const ptr<render::RenderSceneSystem> system_);

	public:
		[[nodiscard]] const ptr<const assets::StaticGeometry> geometryAsset() const noexcept;

		[[nodiscard]] cref<smr<StaticGeometryResource>> geometryResource() const noexcept;
	};
}
