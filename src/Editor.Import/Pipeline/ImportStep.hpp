#pragma once

#include "../Record/ImportRecord.hpp"
#include "../Scene/NeutralScene.hpp"
#include "../Scene/PartKey.hpp"
#include "../Settings/ImportSettings.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets;
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::editor::import {
	struct StepContext {
		ref<engine::diag::DiagnosticSink> sink;
		/** Project-relative path of the source, for record-path diagnostics. */
		StringView source;
		/** Guid a primitive without a material falls back to; unset: no fix is offered. */
		Opt<AssetGuid> defaultMaterial;
		/** The import record's overrides, if one exists; null: none. */
		ptr<const DenseMap<PartKey, DenseMap<String, Override>>> overrides = nullptr;
		/** The scene the step runs on, read by `reject` to check the key. */
		ref<const NeutralScene> scene;
		/** Parts to drop once the step returns; keys are `mesh:`, `skin:` or `image:` keys. */
		DenseSet<PartKey> rejected;
		/** A non-empty diagnostic stops the run and is what `run` returns. */
		engine::diag::Diagnostic fatal;
	};

	/** Emits `diagnostic_` and marks the part for removal. */
	void reject(ref<StepContext> ctx_, ref<const PartKey> key_, mref<engine::diag::Diagnostic> diagnostic_);

	struct ImportStep {
		StringView id;
		u32 order;
		/** Owning: a step built by a factory must outlive its lambda. */
		std::function<void(ref<NeutralScene>, ref<const ImportSettings>, ref<StepContext>)> run;
	};

	namespace stepOrder {
		inline constexpr u32 validate = 100;
		inline constexpr u32 convertSpace = 200;
		inline constexpr u32 foldParts = 300;
		inline constexpr u32 partsMode = 400;
		inline constexpr u32 triangulate = 500;
		inline constexpr u32 normals = 600;
		inline constexpr u32 tangents = 650;
		inline constexpr u32 optimize = 700;
		inline constexpr u32 nameAndUsage = 800;
		inline constexpr u32 resolveMaterials = 900;
		inline constexpr u32 prepareImages = 1000;
	}
}
