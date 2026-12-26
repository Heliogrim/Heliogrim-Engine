#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	/* Same equality as sameSubject: actor and serial, not the location. */
	using SceneHierarchyKey = std::pair<engine::acs::Uid, engine::acs::ComponentSerial>;

	[[nodiscard]] SceneHierarchyKey hierarchyKeyOf(ref<const engine::acs::ComponentKey> key_) noexcept;

	struct SceneHierarchyRow {
		engine::acs::ComponentKey key;
		u32 depth = 0u;
		bool hasChildren = false;
		bool expanded = false;
		bool selected = false;
		String label;

		[[nodiscard]] bool operator==(ref<const SceneHierarchyRow>) const noexcept = default;
	};

	/* The visible rows of the scene hierarchy. Rows and buffers are kept, an unchanged input allocates nothing. */
	class SceneHierarchyRows {
	private:
		Vector<SceneHierarchyRow> _rows;
		size_t _count = 0uLL;

		Vector<std::pair<engine::acs::ComponentKey, ptr<Actor>>> _actors;
		/* Stack of sibling lists, one per open tree level. */
		Vector<ptr<HierarchyComponent>> _siblings;

	public:
		/* expanded_ is sorted. The result is valid until the next call. */
		ref<const Vector<SceneHierarchyRow>> collect(
			std::span<const ptr<Actor>> actors_,
			std::span<const SceneHierarchyKey> expanded_,
			ref<const engine::acs::ComponentKey> selected_
		);

	private:
		void appendComponent(
			ref<const Actor> actor_,
			ptr<const HierarchyComponent> component_,
			const u32 depth_,
			std::span<const SceneHierarchyKey> expanded_,
			ref<const engine::acs::ComponentKey> selected_
		);

		/* The label is left to the caller; the reference is valid until the next row. */
		[[nodiscard]] ref<SceneHierarchyRow> appendRow(
			ref<const engine::acs::ComponentKey> key_,
			const u32 depth_,
			const bool hasChildren_,
			std::span<const SceneHierarchyKey> expanded_,
			ref<const engine::acs::ComponentKey> selected_
		);
	};
}
