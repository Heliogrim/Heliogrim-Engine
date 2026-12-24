#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Cli;
import Engine.Common;
#endif

namespace hg::test {
	enum class SampleMode : u8 {
		eFast,
		eFull
	};

	inline constexpr std::array<engine::cli::Choice<SampleMode>, 2> sampleModes {
		{ { "fast", SampleMode::eFast }, { "full", SampleMode::eFull } }
	};

	struct SampleArgs {
		engine::cli::InputPath in;
		Optional<engine::cli::OutputPath> out;
		Vector<std::filesystem::path> extra;

		bool verbose = false;
		u32 threads = 1;
		s64 offset = 0;
		f32 scale = 1.F;
		Optional<f64> limit;
		engine::cli::Format format = engine::cli::Format::eText;
		SampleMode mode = SampleMode::eFast;
		Utf8String title;
		std::filesystem::path config;
		Optional<engine::cli::OutputPath> report;
		Vector<Utf8String> tags;
	};

	inline constexpr auto sample = engine::cli::command<SampleArgs>(
		"sample",
		"Uses every field type and every rule.",
		engine::cli::positional<&SampleArgs::in>("in.hgtrace", "Input."),
		engine::cli::positional<&SampleArgs::out>("out", "Output."),
		engine::cli::positional<&SampleArgs::extra>("extra", "More inputs.", engine::cli::count(0, 4)),
		engine::cli::option<&SampleArgs::verbose>("verbose", "Flag."),
		engine::cli::option<&SampleArgs::threads>("threads", "Workers.", engine::cli::range(1, 64)),
		engine::cli::option<&SampleArgs::offset>("offset", "Shift.", engine::cli::clamped(-100, 100)),
		engine::cli::option<&SampleArgs::scale>("scale", "Factor.", engine::cli::range(0.F, 10.F)),
		engine::cli::option<&SampleArgs::limit>("limit", "Cap.", engine::cli::conflicts<&SampleArgs::offset>),
		engine::cli::option<&SampleArgs::format>("format", "Output format.", engine::cli::formats),
		engine::cli::option<&SampleArgs::mode>("mode", "Mode.", sampleModes),
		engine::cli::option<&SampleArgs::title>("title", "Title.", engine::cli::required, engine::cli::maxLength(64)),
		engine::cli::option<&SampleArgs::config>("config", "Config file.", engine::cli::needs<&SampleArgs::title>),
		engine::cli::option<&SampleArgs::report>(
			"report",
			"Report file.",
			engine::cli::requiredIf<&SampleArgs::format>(engine::cli::Format::eJson)
		),
		engine::cli::option<&SampleArgs::tags>("tag", "Tags.", engine::cli::count(0, 8), engine::cli::maxLength(16))
	);
}
