#include <Engine.Common/__macro.hpp>
#include <Engine.Common/String/Utf8String.hpp>

import Editor.Boot;
import Engine.Common;
import Engine.Config;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Graphics.Core;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Logging;
import Engine.Scheduler;
import Engine.Storage;
import Engine.Storage.System;

using namespace hg::editor::boot;
using namespace hg::engine;
using namespace hg;

namespace {
	/* resolves `name_` below the project, then the editor asset `shader/` directory; never outside it */
	[[nodiscard]] Opt<String> readShader(const StringView name_);
}

/**/

void editor::boot::initRender() {

	auto graphics = Graphics::get();
	auto device = graphics->getCurrentDevice();
	const auto reader = render::graph::ShaderReader { readShader };
	const auto lightGrid = render::graph::lightGridConfigOf(Engine::getEngine()->getConfig());

	for (auto&& [name, driver] : render::graph::makeGraphRenderers(
		device,
		*Scheduler::get(),
		{
			render::graph::makeEditorRendererSpec("Editor-Renderer"sv, reader, device),
			render::graph::makeSceneViewRendererSpec("Editor-Viewport-Renderer"sv, reader, device, lightGrid)
		}
	)) {
		::hg::assertrt(graphics->addDriver(name, std::move(driver)));
	}
}

/**/

namespace {
	/* resolves `name_` below the project, then the editor asset `shader/` directory; never outside it */
	Opt<String> readShader(const StringView name_) {

		const auto& cfg = Engine::getEngine()->getConfig();
		auto checks = Vector<std::pair<storage::UrlScheme, std::filesystem::path>> {};

		const auto& projectPath = cfg.getTyped<Utf8String>(cfg::ProjectConfigProperty::eLocalAssetPath);
		if (projectPath.has_value() && projectPath->has_value()) {
			if (auto root = engine::fs::Path::fromUtf8(**projectPath); root.has_value()) {
				checks.emplace_back(
					storage::FileProjectScheme,
					std::filesystem::path { ::hg::move(root).value() }.append(R"(shader)").lexically_normal()
				);
			} else {
				IM_CORE_ERRORF("Config path `ProjectConfigProperty::eLocalAssetPath` is not a valid path.");
			}
		}

		const auto& editorPath = cfg.getTyped<Utf8String>(cfg::EditorConfigProperty::eLocalAssetPath);
		if (editorPath.has_value() && editorPath->has_value()) {
			if (auto root = engine::fs::Path::fromUtf8(**editorPath); root.has_value()) {
				checks.emplace_back(
					storage::FileEditorScheme,
					std::filesystem::path { ::hg::move(root).value() }.append(R"(shader)").lexically_normal()
				);
			} else {
				IM_CORE_ERRORF("Config path `EditorConfigProperty::eLocalAssetPath` is not a valid path.");
			}
		}

		const auto nameText = fromByteString(name_);
		const auto nameOpt = nameText.has_value() ? pathFromUtf8(*nameText) : None;
		if (not nameOpt.has_value()) {
			IM_CORE_ERRORF("Shader name is not valid UTF-8.");
			return None;
		}

		const auto& name = *nameOpt;

		auto& system = *StorageModule::get()->getSystem();

		auto failures = engine::diag::Diagnostics {};
		for (const auto& [scheme, base] : checks) {
			const auto candidate = (base / name).lexically_normal();
			const auto relative = candidate.lexically_relative(base);
			if (name.is_absolute() || relative.empty() || *relative.begin() == "..") {
				continue;
			}

			auto text = storage::readTextViaStorage(system, scheme, ::hg::fs::Path { candidate });
			if (not text.has_value()) {
				// a later candidate may still yield text; the errors only matter if none does
				auto diagnostic = ::hg::move(text).error();
				diagnostic.addNote(std::format("while reading shader '{}'", name_));
				failures.emplace_back(::hg::move(diagnostic));
				continue;
			}

			if (text.value().has_value()) {
				return Opt<String> { ::hg::move(text).value().value() };
			}
		}

		engine::diag::logDiagnostics(failures);
		return None;
	}
}
