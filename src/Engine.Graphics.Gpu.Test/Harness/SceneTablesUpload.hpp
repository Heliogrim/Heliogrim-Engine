#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "ExecutorGpu.hpp"
#include "NoInterfaces.hpp"
#include "ScatterPipeline.hpp"
#include "TableSubmission.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.Scene.Gpu;
import std;
#endif

namespace hg::test::gpu {
	template <typename Record_>
	[[nodiscard]] Record_ recordAt(const std::span<const u32> words_, const u64 index_) {
		auto record = Record_ {};
		const auto bytes = std::as_bytes(words_);
		if ((index_ + 1uLL) * sizeof(Record_) > bytes.size()) {
			ADD_FAILURE() << "Record " << index_ << " is past the end of the table";
			return record;
		}

		std::memcpy(&record, bytes.data() + index_ * sizeof(Record_), sizeof(Record_));
		return record;
	}
}

namespace hg::test {
	template <typename Base_>
	class TableReadback :
		public Base_ {
	private:
		friend class TableSubmission<TableReadback>;

	public:
		using Submission = TableSubmission<TableReadback>;

	public:
		[[nodiscard]] uptr<Submission> submit(
			engine::render::graph::SceneTableInputs inputs_,
			ref<const gpu::SubmitOptions> options_ = {}
		) {
			return make_uptr<Submission>(*this, std::move(inputs_), options_);
		}

		/**
		 * Runs the production upload block, then copies every table of the batch to the host, scene tables first.
		 * `submitted_` runs before the wait.
		 */
		[[nodiscard]] gpu::Words run(
			engine::render::graph::SceneTableInputs inputs_,
			ref<const std::function<void()>> submitted_ = {}
		) {
			const auto submission = submit(std::move(inputs_));
			if (submitted_) {
				submitted_();
			}
			return submission->read();
		}

		[[nodiscard]] gpu::Words run(
			ref<const engine::graphics::TableUploads> uploads_,
			ref<const std::function<void()>> submitted_ = {}
		) {
			return run(engine::render::graph::SceneTableInputs { .scene = {}, .geometry = uploads_ }, submitted_);
		}

		[[nodiscard]] gpu::Words run(
			ref<const engine::graphics::scene::SceneUploads> uploads_,
			ref<const std::function<void()>> submitted_ = {}
		) {
			return run(engine::render::graph::SceneTableInputs { .scene = uploads_, .geometry = {} }, submitted_);
		}

		gpu::Words frame(ref<engine::graphics::scene::GpuSceneTables> tables_) {
			auto uploads = tables_.takeUploads();
			auto words = run(uploads);
			tables_.accept(std::move(uploads));
			return words;
		}
	};
}
