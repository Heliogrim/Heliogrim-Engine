#pragma once

#include "../Scene/NeutralScene.hpp"
#include "../Settings/ImportSettings.hpp"
#include "../Settings/SettingsSchema.hpp"
#include "../Source/SourceSet.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::editor::import {
	struct TranslatorInfo {
		StringView id;
		u32 version;
		std::span<const StringView> extensions;
		bool container;
	};

	struct ScenePreview {
		String exporter;
		Axis up = Axis::eY;
		f32 unitMetres = 1.F;
		/** Mesh keys before the pipeline steps, for the import form only; not comparable with the part map (classify uses partKeysOf on the processed scene). */
		Vector<PartKey> parts;
		u64 vertices = 0;
		u64 triangles = 0;
		/** Files a later `translate` needs (glTF `.bin`, image uris), project-relative. */
		Vector<fs::Path> dependencies;
	};

	class Translator {
	public:
		virtual ~Translator() = default;

		[[nodiscard]] virtual ref<const TranslatorInfo> info() const noexcept = 0;

		[[nodiscard]] virtual SettingsSchema settingsSchema() const = 0;

		[[nodiscard]] virtual Result<ScenePreview, engine::diag::Diagnostic> preview(ref<const SourceSet> source_) const = 0;

		[[nodiscard]] virtual Result<NeutralScene, engine::diag::Diagnostic> translate(
			ref<const SourceSet> source_,
			ref<const ImportSettings> settings_,
			ref<engine::diag::DiagnosticSink> sink_
		) const = 0;
	};
}
