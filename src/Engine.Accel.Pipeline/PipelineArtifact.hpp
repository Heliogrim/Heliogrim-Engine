#pragma once

#include "Bind/BindLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
#endif

namespace hg::engine::accel {
	/** One row of the layout record: a symbol's string id mapped to its set, binding and kind. */
	struct LayoutRecordEntry {
		String id;
		u32 set = 0uL;
		u32 binding = 0uL;
		BindType type = BindType::eUniformBuffer;
	};

	/**
	 * @details What the T1a artifact store keeps per `PipelineKey`: everything a backend needs to skip resolve, slice,
	 *  layout, emit and optimise. Spec constant ids by name are carried in
	 *  `InterfaceDesc::specConstantIds`; the pipeline-wide numbering is re-derived with the same rule as
	 *  `assignPipelineSpecConstants` (Ir/Layout.hpp), which the consumer must call instead of reimplementing it.
	 */
	struct PipelineArtifact {
		/** SPIR-V words per stage */
		Vector<Vector<u32>> stages;
		Vector<StageFlagBits> flags;
		Vector<LayoutRecordEntry> layout;
		Vector<PushConstant> constants;
		Vector<lang::ir::InterfaceDesc> interfaces;
	};
}
