#include "pch.h"

/**/

import Editor.Import;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace ImportTranslatorRegistry {
	namespace {
		constexpr auto gltfExtensions = std::array<StringView, 2> { ".gltf", ".glb" };

		class FakeTranslator final :
			public Translator {
		public:
			TranslatorInfo _info { "gltf", 1u, gltfExtensions, true };

			ref<const TranslatorInfo> info() const noexcept override { return _info; }

			SettingsSchema settingsSchema() const override { return {}; }

			Result<ScenePreview, engine::diag::Diagnostic> preview(ref<const SourceSet>) const override {
				return ScenePreview {};
			}

			Result<NeutralScene, engine::diag::Diagnostic> translate(
				ref<const SourceSet>,
				ref<const ImportSettings>,
				ref<engine::diag::DiagnosticSink>
			) const override {
				return NeutralScene {};
			}
		};
	}

	TEST(TranslatorRegistry, ByExtensionCaseInsensitive) {
		auto registry = TranslatorRegistry {};
		auto translator = std::make_unique<FakeTranslator>();
		const auto* raw = translator.get();
		registry.add(std::move(translator));

		EXPECT_EQ(registry.byExtension(".GLB").get(), raw);
		EXPECT_EQ(registry.byExtension("glb").get(), raw);
		EXPECT_EQ(registry.byExtension("xyz").get(), nullptr);
		EXPECT_EQ(registry.byId("gltf").get(), raw);
	}

	TEST(TranslatorRegistry, ByIdUnknownIsNull) {
		auto registry = TranslatorRegistry {};
		registry.add(std::make_unique<FakeTranslator>());

		EXPECT_EQ(registry.byId("fbx").get(), nullptr);
	}
}
