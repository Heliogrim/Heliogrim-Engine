#pragma once

#include <Engine.Common/__macro.hpp>
#include <Engine.Graphics/vkinc.hpp>
#include <cassert>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Asserts;
import Engine.Common;
import Engine.Config;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Logging;
import Engine.Storage;
import Engine.Storage.System;
#endif

namespace hg::engine::render {
	/** Generic (`/`) UTF-8 text of a shader name; `None` when the name is not representable as UTF-8. */
	[[nodiscard]] inline Opt<String> shaderNameText(ref<const std::filesystem::path> name_) {
		const auto utf8 = fs::Path { name_ }.toUtf8();
		if (not utf8.has_value()) {
			return None;
		}

		auto text = String { reinterpret_cast<ptr<const char>>(utf8->data()), utf8->size() };
		std::ranges::replace(text, '\\', '/');
		return Some(::hg::move(text));
	}

	inline string read_shader_file(std::filesystem::path name_) {

		const auto& cfg = Engine::getEngine()->getConfig();
		auto checks = Vector<std::pair<storage::UrlScheme, std::filesystem::path>> {};

		const auto& projectPath = cfg.getTyped<Utf8String>(cfg::ProjectConfigProperty::eLocalAssetPath);
		if (projectPath.has_value() && projectPath->has_value()) {
			if (auto root = fs::Path::fromUtf8(**projectPath); root.has_value()) {
				checks.emplace_back(storage::FileProjectScheme, std::filesystem::path { ::hg::move(root).value() }.append(R"(shader)").lexically_normal());
			} else {
				IM_CORE_ERRORF("Config path `ProjectConfigProperty::eLocalAssetPath` is not a valid path.");
			}
		}

		const auto& editorPath = cfg.getTyped<Utf8String>(cfg::EditorConfigProperty::eLocalAssetPath);
		if (editorPath.has_value() && editorPath->has_value()) {
			if (auto root = fs::Path::fromUtf8(**editorPath); root.has_value()) {
				checks.emplace_back(storage::FileEditorScheme, std::filesystem::path { ::hg::move(root).value() }.append(R"(shader)").lexically_normal());
			} else {
				IM_CORE_ERRORF("Config path `EditorConfigProperty::eLocalAssetPath` is not a valid path.");
			}
		}

		auto& system = *engine::StorageModule::get()->getSystem();
		auto failures = engine::diag::Diagnostics {};
		for (const auto& [scheme, base] : checks) {
			// Note: Includes are module-controlled input; never resolve outside the shader base.
			const auto candidate = (base / name_).lexically_normal();
			const auto relative = candidate.lexically_relative(base);
			if (name_.is_absolute() || relative.empty() || *relative.begin() == "..") {
				continue;
			}

			auto text = storage::readTextViaStorage(system, scheme, fs::Path { candidate });
			if (not text.has_value()) {
				// a later candidate may still yield text; the errors only matter if none does
				auto diagnostic = ::hg::move(text).error();
				diagnostic.addNote(std::format("while reading shader '{}'", shaderNameText(name_).value_or("<non-UTF-8 name>")));
				failures.emplace_back(::hg::move(diagnostic));
				continue;
			}
			if (text.value().has_value()) {
				return ::hg::move(text).value().value();
			}
		}

		engine::diag::logDiagnostics(failures);
		::hg::breakpoint();
		return {};
	}

	/**
	 * Loads an `.asl` module below `shader/`; lowering to GLSL happens per stage when the effect is composed.
	 * Includes resolve below `shader/` as well.
	 *
	 * `vertexOffsets_` maps vertex input ids to their byte offset in the vertex buffer; that layout is C++ data, so
	 * it is supplied here instead of being authored in the module. `vertexFormats_` likewise maps vertex input ids to
	 * the `vk::Format` of the stored attribute where it differs from the shader type (8-bit normalized data read as float).
	 */
	[[nodiscard]] inline smr<accel::lang::Intermediate> makeIrIntermediate(
		std::filesystem::path name_,
		accel::lang::ir::EntryKind entry_,
		std::span<const std::pair<String, u32>> vertexOffsets_ = {},
		std::span<const std::pair<String, s32>> vertexFormats_ = {}
	) {
		using namespace accel::lang;

		auto nameText = shaderNameText(name_);
		if (not nameText.has_value()) {
			IM_CORE_ERRORF("Shader name is not valid UTF-8.");
			::hg::breakpoint();
			return make_smr<Intermediate>();
		}

		const auto name = ::hg::move(*nameText);
		auto parsed =
			ir::parseModule(
				name,
				read_shader_file(std::move(name_)),
				entry_,
				ir::ModuleResolver {
					[](StringView include_) -> Opt<String> {
						auto source = read_shader_file(std::filesystem::path { String { include_ } });
						return source.empty() ? None : Opt<String> { std::move(source) };
					}
				}
			);

		assert(parsed.has_value());
		auto intermediate = make_smr<Intermediate>();
		if (parsed.has_value()) {
			intermediate->ir = make_smr<const ir::Module>(new ir::Module { std::move(parsed).value() });
		}

		for (const auto& [id, offset] : vertexOffsets_) {
			const auto format = std::ranges::find_if(vertexFormats_, [&id](const auto& f_) { return f_.first == id; });
			auto var = make_uptr<accel::lang::Variable>();
			var->annotation = make_uptr<accel::lang::VkBindLocationAnnotation>(
				-1L,
				0L,
				static_cast<s32>(offset),
				make_uptr<accel::lang::SymbolIdAnnotation>(String { id }),
				format != vertexFormats_.end() ? format->second : -1L
			);
			intermediate->rep.globalScope.inbound.emplace_back(std::move(var));
		}

		/* mirror the declared interface so effect-level symbol enumeration (material param pairing, aliasing) sees it */
		if (intermediate->ir != nullptr) {
			auto& scope = intermediate->rep.globalScope;
			for (auto& entry : ir::computeInterface(*intermediate->ir)) {
				/* lambda, not a member-pointer projection: clang crashes in codegen for the projection once this header sits in a module */
				if (entry.implicit || std::ranges::any_of(vertexOffsets_, [&entry](const auto& offset_) { return offset_.first == entry.id; })) {
					continue;
				}
				auto var = make_uptr<accel::lang::Variable>();
				var->annotation = make_uptr<accel::lang::SymbolIdAnnotation>(std::move(entry.id));
				(entry.input ? scope.inbound : scope.outbound).emplace_back(std::move(var));
			}
		}

		return intermediate;
	}
}
