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

	private:
		struct LevelChange {
			Arci<core::Level> level;
			bool add;
		};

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
		bool _simulating = true;

	public:
		/**
		 * Must not overlap a running frame; set it before the universe becomes current.
		 */
		void setSimulating(const bool simulating_) noexcept;

		[[nodiscard]] bool isSimulating() const noexcept;

	private:
		// Question: Should we use Arc<ExclusiveResource< ...<core::Level> >> instead?
		DenseSet<Arci<core::Level>> _levels;
		Opt<Arci<core::Level>> _rootLevel;

		concurrent::ApplyQueue<LevelChange> _levelChanges;

	public:
		void commitLevel(ref<core::Level> level_);

		void uncommitLevel(ref<core::Level> level_);

	public:
		/**
		 * Queue a level to be added by the next applyLevelChanges(); callable from any thread.
		 */
		void addLevel(mref<Arci<core::Level>> level_);

		/**
		 * Queue a level to be removed by the next applyLevelChanges(); callable from any thread.
		 * Returns false for a root-like level, which cannot be removed. True means queued, not that the level is a member; false after teardown().
		 * Changes queued on a universe that is not current stay queued until it is applied or destroyed.
		 */
		bool removeLevel(ref<const Arci<core::Level>> level_);

		/**
		 * Apply queued level adds and removes in call order; must not overlap a stage reading the levels.
		 */
		void applyLevelChanges();

	public:
		[[nodiscard]] std::span<const Arci<core::Level>> getLevels() const noexcept;

		/**
		 * @returns The root level, or an empty Arci after teardown().
		 */
		[[nodiscard]] Arci<core::Level> getRootLevel() const noexcept;

	private:
		void applyAddLevel(mref<Arci<core::Level>> level_);

		void applyRemoveLevel(ref<const Arci<core::Level>> level_);
	};
}
