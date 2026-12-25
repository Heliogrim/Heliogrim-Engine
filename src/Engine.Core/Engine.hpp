#pragma once

#include <Engine.Common/__macro.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Config;
import Engine.Event;
import Engine.Module;
import Engine.Reflect;
#endif

namespace hg::engine::core {
	enum class EngineState : u8;

	class Session;
	class SessionState;

	class Timing;

	class Universe;
	class UniverseContext;
}

namespace hg::engine {
	class macro_novtable Engine :
		public InheritBase<Engine> {
	public:
		using this_type = Engine;

	protected:
		Engine();

	public:
		~Engine() override;

	protected:
		/**
		 * The cached engine instance pointer
		 *  This is used for easier access due to unknown or ambiguous entry points
		 */
		static constinit std::atomic<ptr<Engine>> _cached;

	public:
		/**
		 * Get the cached engine instance pointer
		 */
		[[nodiscard]] static nmpt<Engine> getEngine() noexcept;

	private:
		/**
		 * Privately scoped tidy function to enforce lifecycle based destruction
		 */
		void tidy();

	private:
		/*
		 * Engine Scope Lifecycle:
		 *
		 * > Nil
		 *      > preInit
		 *      | - core modules
		 *      | - independent resource pointer
		 *      | - out of order creation
		 *          > init
		 *          | - resolved module references
		 *          | - resolved dependencies
		 *          | - order dependent creation
		 *          | - sub-module instantiation
		 *          | - primary function invocation (e.g. `Scheduler Loop`, `Resource Databases`)
		 *              > postInit
		 *              | - dispatch of generative tasks
		 *              |   - create default generative resources (e.g. `BRDF Lut`, `Skybox Texture`, `Pseudo Directories`)
		 *              | - dispatch of loading tasks
		 *              |   - resource indexing
		 *              |   - default resource loading (e.g. `Default Textures`, `User Preferences`)
		 *              | - dispatch of streaming tasks
		 *              |   - create stream caches
		 *              |   - preparation of stream archives to fast-load resources (e.g. `Serialized Scenes`, `Asset Resources`)
		 *                  <> start
		 *                  | - schedule main logic
		 *                  |   - schedule main graphics loop
		 *                  |   - schedule main audio loop
		 *                  |   - schedule main physics loop
		 *                  |   - schedule main input loop
		 *                  | - register / capture / activate system listeners
		 *                  |   - interrupt listeners
		 *                  |   - network event listeners
		 *                  | - enqueue user logic
		 *                  |   - dispatch actor based logic
		 *                  |   - dispatch system based logic
		 *                  <> stop
		 *                  | - drop scene / actors space logic
		 *                  | - shutdown user infused system logic
		 *                  | - de-synchronize graphics loop
		 *                  | - de-synchronize audio loop
		 *                  | - de-synchronize physics loop
		 *                  | - de-synchronize input loop
		 *              < shutdown
		 *              | - drop generative tasks
		 *              | - drop loading tasks
		 *              | - drop streaming tasks
		 *              | - release non-system assets
		 *              | - release non-system resources
		 *              | - disable secondary modules
		 *              | - drop unlinked secondary modules
		 *              | - drop left schedules tasks
		 *              | - drop system listeners
		 *          [< shutdown]
		 *          (Fine-granular shutdown is not required due to already resolved dependency chains which is a initialization problem)
		 *      < exit
		 *      | - drop left caches
		 *      | - drop left system resources
		 *      | - drop left secondary modules
		 *      | - release all modules including core modules
		 * > Nil
		 */

	private:
		std::atomic_uint_fast8_t _engineState;

	protected:
		bool setEngineState(core::EngineState state_);

	public:
		[[nodiscard]] core::EngineState getEngineState() const noexcept;

	public:
		/**
		 * Invoked before initialization
		 *
		 * @details Used to create primary modules and resource pointers without order dependencies
		 *
		 * @author Julius
		 * @date 08.12.2022
		 *
		 * @blocking At least until attempted state change
		 *
		 * @returns True if succeeded, otherwise false due to failure or invalid state change
		 */
		virtual bool preInit() = 0;

		/**
		 * Initialization Stage
		 *
		 * @details Used to resolve module dependencies and sharing of resource pointers, booting up sub-modules and starting primary functions
		 *
		 * @author Julius
		 * @date 08.12.2022
		 *
		 * @blocking At least until attempted state change
		 *
		 * @returns True if succeeded, otherwise false due to failure or invalid state change
		 */
		virtual bool init() = 0;

		/**
		 * Invoked after initialization
		 *
		 * @details Used to dispatch generative, loading or streaming operations based on initialized modules and resources
		 *
		 * @author Julius
		 * @date 08.12.2022
		 *
		 * @blocking At least until attempted state change
		 *
		 * @returns True if succeeded, otherwise false due to failure or invalid state change
		 */
		virtual bool postInit() = 0;

		/**
		 * Start running the engine core loops and logic
		 *
		 * @blocking At least until attempted state change
		 *
		 * @returns True if succeeded, otherwise false due to failure or invalid state change
		 */
		virtual bool start() = 0;

		/**
		 * Stop running the engine core loops and logic
		 *
		 * @blocking At least until attempted state change
		 *
		 * @returns True if succeeded, otherwise false due to failure or invalid state change
		 */
		virtual bool stop() = 0;

		/**
		 * Shutdown operating logic
		 *
		 * @details Will release secondary resources and module, stop generative, loading or streaming logic and shutdown captured logic.
		 *
		 * @author Julius
		 * @date 08.12.2022
		 *
		 * @blocking At least until attempted state change
		 *
		 * @returns True if succeeded, otherwise false due to failure or invalid state change
		 */
		virtual bool shutdown() = 0;

		/**
		 * Exit the engine scope
		 *
		 * @details Will release left resources and modules completely
		 *
		 * @author Julius
		 * @date 08.12.2022
		 *
		 * @blocking At least until attempted state change
		 *
		 * @returns True if succeeded, otherwise false due to failure or invalid state change
		 */
		virtual bool exit() = 0;

	public:
		[[nodiscard]] virtual ref<Config> getConfig() const noexcept = 0;

		[[nodiscard]] virtual ref<GlobalEventEmitter> getEmitter() const noexcept = 0;

		[[nodiscard]] virtual ref<core::Modules> getModules() const noexcept = 0;

		[[nodiscard]] virtual ref<core::Timing> getTiming() const noexcept = 0;

	public:
		[[nodiscard]] virtual std::span<const nmpt<core::UniverseContext>> getUniverseContexts() const noexcept = 0;

	private:
		concurrent::ApplyQueue<SharedPtr<core::Universe>> _removedUniverses;

	protected:
		/**
		 * Queue a universe for removal; the teardown stage emits the remove event and releases it.
		 */
		void enqueueRemovedUniverse(mref<SharedPtr<core::Universe>> universe_);

	public:
		virtual void addUniverse(mref<SharedPtr<core::Universe>> universe_) = 0;

		virtual void removeUniverse(mref<SharedPtr<core::Universe>> universe_) = 0;

		/**
		 * Remove queued universes one at a time (emit remove event, then release); called by the teardown stage.
		 */
		void drainRemovedUniverses();

		/**
		 * Drain the queued universes and refuse further ones, once the pipeline has stopped; the engine does not start again.
		 * No Destroy may be in flight: a later removal is released at once on its caller, without a lock.
		 */
		void closeRemovedUniverses();

		/**
		 * Whether queued universes are still waiting for (or inside) a drain.
		 */
		[[nodiscard]] bool hasPendingRemovedUniverses() const noexcept;

	private:
		void releaseRemovedUniverse(mref<SharedPtr<core::Universe>> universe_);
	};
}
