#pragma once

#include "ImportStep.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets;
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::editor::import {
	class ImportPipeline {
	private:
		Vector<ImportStep> _steps;

	public:
		/** Keeps the steps sorted by `order`; equal orders keep insertion order. */
		void add(mref<ImportStep> step_);

		/**
		 * Rejected parts are removed after each step; a `fatal` step ends the run with an error.
		 */
		[[nodiscard]] Result<void, engine::diag::Diagnostic> run(
			ref<NeutralScene> scene_,
			ref<const ImportSettings> settings_,
			const StringView source_,
			// the editor's import service is to pass `assets::materials::default_brdf_guid`
			const Opt<AssetGuid> defaultMaterial_,
			ref<engine::diag::DiagnosticSink> sink_,
			// the import record's overrides, if one exists; null: none
			ptr<const DenseMap<PartKey, DenseMap<String, Override>>> overrides_ = nullptr
		) const;
	};
}
