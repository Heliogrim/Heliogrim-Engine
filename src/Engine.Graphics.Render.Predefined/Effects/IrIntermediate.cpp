module;

#include <Engine.Common/__macro.hpp>
#include <Engine.Common/String/Utf8String.hpp>

module Engine.Graphics.Render.Predefined;

import Engine.Common;
import Engine.Logging;

using namespace ::hg;

Opt<String> engine::render::resolveShaderInclude(StringView include_) {
	const auto includeText = fromByteString(include_);
	const auto includePath = includeText.has_value() ? pathFromUtf8(*includeText) : None;
	if (not includePath.has_value()) {
		IM_CORE_ERRORF("Shader include name is not valid UTF-8.");
		return None;
	}

	auto source = read_shader_file(*includePath);
	return source.has_value() && not source->empty() ? ::hg::move(source) : None;
}
