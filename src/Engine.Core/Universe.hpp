#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg {
	class Actor;
}

namespace hg::engine::core {
	class Level;
}

namespace hg::engine::cell {
	class CellStreaming;
}

namespace hg::engine::scene {
	class SceneBase;
}

namespace hg::engine::core {
	class Universe {
	public:
		using this_type = Universe;

	public:
		Universe(
			mref<uptr<scene::SceneBase>> scene_,
			mref<DenseSet<Arci<core::Level>>> levels_
		);

		Universe(cref<this_type>) = delete;

		Universe(mref<this_type>) noexcept = delete;

		~Universe();

	public:
		/**
		 * Releases levels and scene registrations; idempotent.
		 */
		void teardown();

	private:
		uptr<scene::SceneBase> _scene;
		uptr<cell::CellStreaming> _cellStreaming;

	public:
		/**
		 * Destroys a cell member through the cell streaming.
		 * @returns false if there is no cell streaming or the actor is no cell member
		 */
		bool destroyCellMember(nmpt<Actor> actor_) const;

	public:
		// Registers each non-null actor with the scene once.
		void publishActors(std::span<const ptr<Actor>> actors_);

		[[nodiscard]] nmpt<scene::SceneBase> getScene() const noexcept;

		/**
		 * @returns the cell streaming of this universe; valid until teardown()
		 */
		[[nodiscard]] ref<cell::CellStreaming> getCellStreaming() const noexcept;

		[[nodiscard]] bool hasCellStreaming() const noexcept;

	private:
		// Question: Should we use Arc<ExclusiveResource< ...<core::Level> >> instead?
		DenseSet<Arci<core::Level>> _levels;
		Opt<Arci<core::Level>> _rootLevel;

	public:
		void commitLevel(ref<core::Level> level_);

		void uncommitLevel(ref<core::Level> level_);

	public:
		void addLevel(mref<Arci<core::Level>> level_);

		[[nodiscard]] std::span<const Arci<core::Level>> getLevels() const noexcept;

		/**
		 * @returns The root level, or an empty Arci after teardown().
		 */
		[[nodiscard]] Arci<core::Level> getRootLevel() const noexcept;

		void removeLevel(cref<Arci<core::Level>> level_);
	};
}
