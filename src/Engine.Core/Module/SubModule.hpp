#pragma once

#include <Engine.Common/__macro.hpp>

#include "DependencyKey.hpp"
#include "SubModuleDependency.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine {
	class Engine;
}

namespace hg::engine::core {
	class macro_novtable SubModule {
	public:
		explicit constexpr SubModule(const non_owning_rptr<Engine> engine_) :
			_engine(engine_) {}

		constexpr virtual ~SubModule() = default;

	protected:
		const non_owning_rptr<Engine> _engine;

	public:
		[[nodiscard]] virtual DependencyKey moduleKey() const noexcept = 0;

		[[nodiscard]] virtual cref<CompactSet<SubModuleDependency>> dependencies() const noexcept = 0;

	public:
		virtual void setup() = 0;

		virtual void start() = 0;

		/**
		 * Stop the module.
		 *
		 * @details Runs between frames (`CompositePipeline::runBetweenFrames`); no stage executes meanwhile. All work of the
		 *  stop must be finished when this returns: core modules stop after it without draining other stages, so work
		 *  posted to a stage or task here may run after core modules stopped, and waiting on a stage here deadlocks.
		 */
		virtual void stop() = 0;

		virtual void destroy() = 0;
	};
}
