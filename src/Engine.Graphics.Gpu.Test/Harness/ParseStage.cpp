#include "ParseStage.hpp"

#include <Engine.Common/String/Utf8String.hpp>
#include <Engine.Graphics/vkinc.hpp>

import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::accel;
using namespace hg::engine;
using namespace hg;

namespace {
	[[nodiscard]] Opt<String> readShaderInclude(const StringView include_) {
		const auto base = std::filesystem::path { HG_TEST_SHADER_ROOT }.lexically_normal();
		const auto utf8 = fromByteString(include_);
		const auto decoded = utf8.has_value() ? pathFromUtf8(*utf8) : None;
		if (not decoded.has_value()) {
			return None;
		}

		const auto& name = *decoded;
		// Note: Includes are module-controlled input; never resolve outside the shader base.
		const auto candidate = (base / name).lexically_normal();
		const auto relative = candidate.lexically_relative(base);
		if (name.is_absolute() || relative.empty() || *relative.begin() == "..") {
			return None;
		}
	
		std::ifstream in { candidate, std::ios::binary };
		if (not in) {
			return None;
		}
	
		std::stringstream text;
		text << in.rdbuf();
		return SomeVal<String>(text.str());
	}
}

ParsedStage hg::test::gpu::parseStage(const StringView name_, const StringView source_, const lang::ir::EntryKind entry_) {
	using namespace accel::lang;

	auto parsed = ir::parseModule(name_, source_, entry_, ir::ModuleResolver { readShaderInclude });
	if (not parsed.has_value()) {
		String text;
		for (const auto& diagnostic : parsed.error()) {
			text += diag::render(diagnostic, nullptr);
		}
		return { nullptr, std::move(text) };
	}

	auto intermediate = make_smr<Intermediate>();
	intermediate->ir = make_smr<const ir::Module>(new ir::Module { std::move(parsed).value() });

	// Mirror the declared interface so effect-level symbol enumeration sees it, as `makeIrIntermediate` does.
	auto& scope = intermediate->rep.globalScope;
	for (auto& entry : ir::computeInterface(*intermediate->ir)) {
		if (entry.implicit) {
			continue;
		}

		auto var = make_uptr<Variable>();
		var->annotation = make_uptr<SymbolIdAnnotation>(std::move(entry.id));
		(entry.input ? scope.inbound : scope.outbound).emplace_back(std::move(var));
	}
	return { std::move(intermediate), {} };
}
