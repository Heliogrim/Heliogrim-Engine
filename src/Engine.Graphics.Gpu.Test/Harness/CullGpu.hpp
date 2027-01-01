#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "ExecutorGpu.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene.Gpu;
import Engine.Scheduler;
import std;
#endif

namespace hg::test::gpu {
	inline constexpr auto cellSize = 256.;
	inline constexpr auto eye = std::array { 3., -2., 5. };
	inline constexpr auto templateViews = 6u;

	/** Host copies of the tables `cull::instances` reads. */
	struct CullScene {
		Vector<engine::graphics::scene::InstanceTransform> transforms {};
		Vector<engine::graphics::scene::InstanceRefs> refs {};
		Vector<u32> escapedSlots {};
		Vector<engine::graphics::GeometryEntry> geometries {};
		Vector<u32> geometryClasses {};
		Vector<engine::graphics::scene::CullClass> classes {};
		Vector<engine::graphics::GeometrySection> sections {};
		Vector<engine::graphics::scene::SlotIndexEntry> slotIndex {};
		Vector<engine::graphics::scene::SlotBins> slotBins {};
		Vector<engine::graphics::scene::DrawSlot> drawSlots {};
	};

	/** What a test changes about the draw generation. */
	struct DrawTest {
		engine::render::graph::DrawGuard removed = engine::render::graph::DrawGuard::eNone;
		/** The view of the first batch that gets the pairs of `second`. */
		u32 view = 0u;
		/** Appended in a second phase, followed by 64 stale pairs of `staleInstance`; empty runs one phase. */
		Vector<engine::graphics::scene::DrawPair> second {};
		/** Clears the cursors between the phases, which no frame may do. */
		bool resetCursors = false;
	};

	inline constexpr auto stalePairs = 64u;
	inline constexpr auto staleInstance = 0xDEADBEEFu;

	struct BatchResult {
		engine::graphics::scene::CullArgs args {};
		Vector<engine::graphics::scene::CullLeaf> leaves {};
		Vector<u32> marks {};
		/** The whole pair buffer of the batch and one cursor per view of the batch; only with a scene. */
		Vector<engine::graphics::scene::DrawPair> pairs {};
		Vector<engine::graphics::scene::DrawCursor> cursors {};
		/** Of the views of all batches; only with a scene. */
		Vector<u32> slotCounts {};
		/** The whole record buffer of the batch; only with a scene. */
		Vector<engine::graphics::scene::DrawRecord> records {};
		/** These three hold the views of all batches; only with a scene. */
		Vector<engine::graphics::scene::DrawCommand> commands {};
		Vector<u32> drawCounts {};
		Vector<engine::graphics::scene::DrawPhaseEnds> phases {};
		/** The same of the second phase, if there is one. */
		Vector<u32> secondSlotCounts {};
		Vector<engine::graphics::scene::DrawCommand> secondCommands {};
		Vector<u32> secondDrawCounts {};
		/** One per view of the batch; only with a scene and `CullChecks::eCount`. */
		Vector<engine::graphics::scene::CullCounters> counters {};
	};

	/** Submits one frame of the graph and waits for it. Aborts on a hang or a lost device. */
	using CullSubmit = std::function<void()>;
	using CullBodyFn = std::function<void(ref<const CullSubmit>)>;

	struct CullFiber {
		/** False if the job did not finish in time. */
		std::function<bool(std::function<void()>)> run {};
		std::function<void(std::function<void()>)> wait {};
	};

	struct CullGraph {
		engine::render::graph::Declaration declaration {};
		Vector<std::pair<engine::render::graph::ResourceHandle, engine::render::graph::DeviceResource>> imports {};
		/** Returns the body to record for a pass; unset keeps the body of the pass. */
		std::function<ptr<engine::render::graph::PassBody>(
			StringView,
			ptr<engine::render::graph::PassBody>,
			ref<Vector<engine::render::graph::ErasedBody>>
		)> wrap {};
	};

	// 0 is the camera, 1 to 4 are shadow cascades, 5 has a range sphere
	[[nodiscard]] engine::graphics::scene::ViewRecord makeView(const u32 index_);

	/** Fails the test if an index the cull shaders follow leaves its table. Tables are only checked with a scene. */
	void expectFitsTables(
		ref<const engine::graphics::scene::CullInputs> inputs_,
		const std::span<const engine::graphics::scene::InstanceBlock> blocks_,
		const ptr<const CullScene> scene_
	);

	/** Compiles the graph and hands `body_` the frame submit. `body_` does not run once the test has failed. */
	void runCullGraph(
		ref<const sptr<engine::graphics::Device>> device_,
		ref<engine::Scheduler> scheduler_,
		ref<const CullFiber> fiber_,
		CullGraph graph_,
		ref<const engine::graphics::scene::CullInputs> inputs_,
		ref<const CullBodyFn> body_
	);

	/**
	 * Appends the `count_` pairs of `source_` to the list of view `view_`, then writes `stale_` pairs behind the cursor
	 * that only the scatter can pick up. Returns the outputs with the slot counts of this second phase.
	 */
	[[nodiscard]] engine::render::graph::CullOutputs declareAppendSecond(
		ref<engine::render::graph::BlockBuilder> builder_,
		const engine::render::graph::ResourceHandle source_,
		ref<const engine::render::graph::CullOutputs> outputs_,
		ref<const engine::graphics::scene::CullInputs> inputs_,
		const u32 view_,
		const u32 count_,
		const u32 stale_
	);

	template <typename Base_>
	class CullRunner :
		public Base_ {
	protected:
		void runCull(CullGraph graph_, ref<const engine::graphics::scene::CullInputs> inputs_, ref<const CullBodyFn> body_) {
			const auto fiber = CullFiber {
				.run = [this](std::function<void()> job_) {
					auto done = std::atomic<u32> { 0u };
					this->onFiber([&] { job_(); ++done; });
					return Base_::eventually(done, 1u);
				},
				.wait = [this](std::function<void()> job_) { this->awaitOnFiber(std::move(job_)); }
			};

			runCullGraph(this->device(), *this->_scheduler, fiber, std::move(graph_), inputs_, body_);
		}
	};

	class CullGpu :
		public CullRunner<ExecutorGpu> {
	protected:
		/** One frame of prepare, nodes, instances, draw generation, the indirect consumer and the readback. Aborts on a hang. */
		[[nodiscard]] Vector<BatchResult> cull(
			ref<const engine::graphics::scene::CullInputs> inputs_,
			const std::span<const engine::graphics::scene::InstanceBlock> blocks_,
			const u32 markCount_,
			const ptr<const CullScene> scene_ = nullptr,
			const engine::render::graph::CullChecks checks_ = engine::render::graph::CullChecks::eNone,
			ref<const DrawTest> test_ = {}
		);
	};
}
