#pragma once

#include "Compile/Barriers.hpp"
#include "Compile/CompileContext.hpp"
#include "Compile/Lifetimes.hpp"
#include "Compile/LoadStore.hpp"
#include "Compile/Switches.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Common;
import Engine.Observability;
#endif

namespace hg::engine::render::graph {
	/**
	 * Hashes are deterministic within a process, not stable across builds. The target extent is not part of the key (D3).
	 * shortcut: a 64-bit hash compare, collisions accepted at per-renderer cache scale; upgrade by storing slot names and sorted features in the key.
	 */
	struct GraphKey {
		u64 shape;
		u64 features;
		u64 settings;

		[[nodiscard]] bool operator==(ref<const GraphKey>) const noexcept = default;
	};

	struct GraphKeyHash {
		[[nodiscard]] u64 operator()(ref<const GraphKey> key_) const noexcept;
	};

	/** Order-independent: hashes the interned names sorted, duplicates once. */
	[[nodiscard]] u64 hashOf(ref<const FeatureSet> features_);

	/** `name` views the declaration's readback name, valid while the `CompiledGraph` lives; `position` indexes `passes()`. */
	struct CompiledReadback {
		ReadbackHandle handle;
		StringView name;
		ResourceView source;
		ResourceHandle target;
		u32 position;
	};

	/**
	 * The immutable result of one compile. Alias placement depends on the target extent, so the frame state plans it from
	 * `graph()`, `passes()` and `lifetimes()` (D3).
	 */
	class CompiledGraph final :
		public ArcFromThis<CompiledGraph> {
	public:
		using this_type = CompiledGraph;

	public:
		CompiledGraph(
			GraphKey key_,
			ExpandedGraph graph_,
			Vector<PassHandle> passes_,
			Lifetimes lifetimes_,
			FrameBarriers barriers_,
			Vector<SwitchRange> switchTables_,
			Vector<accel::FixedState> passStates_,
			Vector<diag::Diagnostic> warnings_ = {},
			Vector<Vector<AttachmentOps>> attachments_ = {},
			Vector<CompiledReadback> readbacks_ = {}
		);

		~CompiledGraph();

	private:
		GraphKey _key;
		ExpandedGraph _graph;
		Vector<PassHandle> _passes;
		Lifetimes _lifetimes;
		FrameBarriers _barriers;
		Vector<SwitchRange> _switchTables;
		Vector<accel::FixedState> _passStates;
		Vector<diag::Diagnostic> _warnings;
		Vector<Vector<AttachmentOps>> _attachments;
		Vector<ptr<const obs::SpanSite>> _passSites;
		Vector<CompiledReadback> _readbacks;

	public:
		[[nodiscard]] ref<const GraphKey> key() const noexcept;

		[[nodiscard]] ref<const ExpandedGraph> graph() const noexcept;

		/** Live passes in execution order. */
		[[nodiscard]] ref<const Vector<PassHandle>> passes() const noexcept;

		[[nodiscard]] ref<const Lifetimes> lifetimes() const noexcept;

		[[nodiscard]] ref<const FrameBarriers> barriers() const noexcept;

		[[nodiscard]] ref<const Vector<SwitchRange>> switchTables() const noexcept;

		/** Per position in `passes()`. */
		[[nodiscard]] ref<const Vector<accel::FixedState>> passStates() const noexcept;

		/** Non-error diagnostics of bind, validate and the zone check. */
		[[nodiscard]] ref<const Vector<diag::Diagnostic>> warnings() const noexcept;

		/** Per position in `passes()`: the derived load and store ops of its attachment uses. */
		[[nodiscard]] ref<const Vector<Vector<AttachmentOps>>> attachments() const noexcept;

		[[nodiscard]] ref<const Vector<DeclaredHostTask>> hostTasks() const noexcept;

		/** Empty for graphs without readbacks. */
		[[nodiscard]] ref<const Vector<CompiledReadback>> readbacks() const noexcept;

		/** Per position in `passes()`: label site registered once at compile. */
		[[nodiscard]] ref<const Vector<ptr<const obs::SpanSite>>> passSites() const noexcept;
	};
}
