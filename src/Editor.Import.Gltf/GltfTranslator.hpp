#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Import;
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::editor::import {
	/**
	 * glTF 2.0 (`.gltf`, `.glb`); parses through cgltf from the `SourceSet`, never from disk.
	 * Meshes (meshopt decoded, skinning streams, morph targets), materials, images, nodes, skins, clips, camera and light names. Draco is refused (`IMP0007`).
	 */
	class GltfTranslator final :
		public Translator {
	public:
		[[nodiscard]] ref<const TranslatorInfo> info() const noexcept override;

		[[nodiscard]] SettingsSchema settingsSchema() const override;

		[[nodiscard]] Result<ScenePreview, engine::diag::Diagnostic> preview(ref<const SourceSet> source_) const override;

		[[nodiscard]] Result<NeutralScene, engine::diag::Diagnostic> translate(
			ref<const SourceSet> source_,
			ref<const ImportSettings> settings_,
			ref<engine::diag::DiagnosticSink> sink_
		) const override;
	};
}
