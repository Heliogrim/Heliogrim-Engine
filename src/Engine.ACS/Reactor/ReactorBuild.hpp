#pragma once

#include <span>

#include "ReactorRegistry.hpp"
#include "ReactorTables.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg {
	class ActorClass;
}

namespace hg::engine::acs {
	struct OwnedShapeDesc {
		ptr<const void> shape;
		Vector<ShapeEntry> entries;

		[[nodiscard]] ShapeDesc view() const noexcept;
	};

	/** The shape is the class address; entries in entry order. */
	[[nodiscard]] OwnedShapeDesc describeShape(ref<const ::hg::ActorClass> class_);

	struct ReactorBuildError {
		enum class Kind : u8 {
			/** One function registered twice. */
			eDuplicateReactor,
			/** .before or an order pair names a function that is not registered. */
			eUnknownReactor,
			/** An emit names a field with no registered accumulator [32]. */
			eUnknownMessage,
			/** feedback() stated before any emit. */
			eFeedbackWithoutEmit,
			/** Two writers of one component or inbox with no order between them [15]. */
			eUnorderedWriters,
			/** Declared and derived order form a cycle [15]. */
			eOrderCycle,
			eFlowCycle,
			eAmbiguousComponent,
			eUnknownTag
		};

		Kind kind;
		/** The pair, or the cycle in edge order. */
		Vector<ReactorId> reactors;
		/** The component, message or function tag in question, or null. */
		ptr<const void> what = nullptr;
		ptr<const void> shape = nullptr;
	};

	/** Returns all errors of the first failing step and no tables. */
	[[nodiscard]] Result<ReactorTables, Vector<ReactorBuildError>> buildReactorTables(
		ref<const ReactorRegistry> registry_,
		std::span<const ShapeDesc> shapes_
	);
}
