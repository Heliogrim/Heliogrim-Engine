#include <Engine.Common/Algo/Copy.hpp>
#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "SettingsList.hpp"

#include "Paging.hpp"
#include "ReadCommands.hpp"

import Editor.Agent;
import Editor.Agent.Protocol;
import Engine.Cli;
import Engine.Common;
import Engine.Config;
import Engine.Core;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	struct SettingsListArgs {
		u32 limit = 50u;
		Optional<Utf8String> after;
		Optional<Utf8String> name;
		cli::Format format = cli::Format::eText;
	};

	constexpr auto settingsListCommand = cli::command<SettingsListArgs>(
		"settings-list",
		"Lists the settings with type and value; secret values are not shown.",
		cli::option<&SettingsListArgs::limit>("limit", "Rows per page.", cli::range(1, 500)),
		cli::option<&SettingsListArgs::after>("after", "Cursor of the previous page."),
		cli::option<&SettingsListArgs::name>("name", "Only settings whose name holds this text."),
		cli::option<&SettingsListArgs::format>("format", "Output format.", cli::formats)
	);

	[[nodiscard]] String valueText(ref<const SettingKey> key_, ref<const Config> config_);

	Result<cli::Outcome, diag::Diagnostic> runSettingsList(ref<const SettingsListArgs> args_, ref<CommandOutput> out_);
}

void hg::editor::agent::registerSettingsListCommand(ref<CommandRegistry> registry_) {
	registry_.add<settingsListCommand, &runSettingsList>(PermissionLevel::eRead, false);
}

std::span<const Setting> hg::editor::agent::settingsTable() {

	using enum cfg::EditorConfigProperty;
	using Project = cfg::ProjectConfigProperty;
	using Render = cfg::RenderConfigProperty;
	using Scheduler = cfg::SchedulerConfigProperty;

	/* Secret are paths outside the project which hold the user name. */
	static const Setting table[] {
		{ "audio.stft_size", "u32", cfg::AudioConfigProperty::eStftSize, false, "Window size of the audio short-time Fourier transform." },
		{ "editor.asset_path", "path", eLocalAssetPath, true, "Asset folder of the editor." },
		{ "editor.cache_path", "path", eLocalCachePath, true, "Cache folder of the editor." },
		{ "editor.editor_path", "path", eLocalEditorPath, true, "Installation folder of the editor." },
		{ "physics.width", "u32", cfg::PhysicsConfigProperty::eWidth, false, "Number of physics workers." },
		{ "project.asset_path", "path", Project::eLocalAssetPath, false, "Asset folder of the project." },
		{ "project.base_path", "path", Project::eLocalBasePath, false, "Root folder of the project." },
		{ "project.cache_path", "path", Project::eLocalCachePath, false, "Cache folder of the project." },
		{ "project.title", "text", Project::eProjectTitle, false, "Title of the project." },
		{ "render.light_density", "u32", Render::eLightDensity, false, "Light density of the renderer." },
		{ "render.max_visible_lights", "u32", Render::eMaxVisibleLights, false, "Upper bound of visible lights." },
		{ "scheduler.background_floor", "u32", Scheduler::eBackgroundFloor, false, "Workers reserved for background tasks." },
		{ "scheduler.frame_wait_limit", "u32", Scheduler::eFrameWaitLimit, false, "Limit of waits within a frame." },
		{ "scheduler.interactive_floor", "u32", Scheduler::eInteractiveFloor, false, "Workers reserved for interactive tasks." },
		{ "scheduler.lane_reserve", "u32", Scheduler::eLaneReserve, false, "Lanes kept in reserve." },
		{ "scheduler.lane_slice", "u32", Scheduler::eLaneSlice, false, "Time slice of a lane." },
		{ "scheduler.worker_count", "u32", Scheduler::eWorkerCount, false, "Number of scheduler workers." },
		{ "scheduler.worker_reserve", "u32", Scheduler::eWorkerReserve, false, "Workers kept in reserve." }
	};
	return table;
}

Vector<String> hg::editor::agent::secretValues(std::span<const Setting> table_, ref<const Config> config_) {

	auto values = Vector<String> {};
	for (const auto& setting : table_) {
		if (setting.secret) {
			values.push_back(valueText(setting.key, config_));
		}
	}
	std::erase_if(values, [](ref<const String> value_) { return value_.empty(); });
	return values;
}

String hg::editor::agent::foldedPath(const StringView text_) {

	auto folded = String {};
	folded.reserve(text_.size());
	for (const auto sign : text_) {
		if (sign == '/' || sign == '\\') {
			if (not folded.ends_with('/')) {
				folded.push_back('/');
			}

		} else {
			folded.push_back(sign >= 'A' && sign <= 'Z' ? static_cast<char>(sign - 'A' + 'a') : sign);
		}
	}
	if (folded.ends_with('/')) {
		folded.pop_back();
	}
	return folded;
}

void hg::editor::agent::writeSettings(
	ref<CommandOutput> out_,
	std::span<const Setting> table_,
	ref<const Config> config_,
	const StringView name_,
	const StringView after_,
	const u32 limit_
) {

	auto secrets = Vector<String> {};
	for (const auto& value : secretValues(table_, config_)) {
		if (auto folded = foldedPath(value); not folded.empty()) {
			secrets.emplace_back(std::move(folded));
		}
	}

	const auto filter = foldedPath(name_);
	auto settings = Vector<Setting> {};
	std::ranges::copy_if(table_, std::back_inserter(settings), [&filter](ref<const Setting> setting_) {
		return foldedPath(setting_.name).contains(filter);
	});
	std::ranges::sort(settings, {}, &Setting::name);

	auto names = Vector<String> {};
	TransformTo(settings, std::back_inserter(names), [](ref<const Setting> setting_) { return String { setting_.name }; });
	const auto page = pageAfter(names, after_, limit_);

	out_.setColumns({ "name", "type", "value", "description" });
	for (auto i = page.begin; i < page.end; ++i) {
		const auto& setting = settings[i];
		/* a secret value is never read, so it cannot reach any output */
		auto value = setting.secret ? String { "<secret>" } : valueText(setting.key, config_);
		if (const auto folded = foldedPath(value); std::ranges::any_of(secrets, [&folded](ref<const String> secret_) {
			return folded.contains(secret_);
		})) {
			value = "<secret>";
		}
		const auto shown = value.empty() ? StringView { "<unset>" } : StringView { value };
		out_.addRow({ setting.name, setting.type, shown, setting.description });
	}
	if (page.hasMore) {
		out_.setNext(names[page.end - 1uLL]);
	}
}

/**/

namespace {
	String valueText(ref<const SettingKey> key_, ref<const Config> config_) {

		const auto value = std::visit([&config_](const auto key_) { return config_.get(key_); }, key_);
		if (not value.has_value()) {
			return {};
		}

		return std::visit(
			[]<typename Value_>(ref<const Value_> value_) -> String {
				if constexpr (std::same_as<Value_, std::monostate>) {
					return {};

				} else if constexpr (std::same_as<Value_, Utf8String>) {
					return toByteString(value_);

				} else if constexpr (std::same_as<Value_, String> || std::same_as<Value_, StringView>) {
					return String { value_ };

				} else {
					return std::format("{}", value_);
				}
			},
			*value
		);
	}

	Result<cli::Outcome, diag::Diagnostic> runSettingsList(ref<const SettingsListArgs> args_, ref<CommandOutput> out_) {

		const auto engine = Engine::getEngine();
		if (engine == nullptr) {
			return diag::Diagnostic::error(codes::agt("not-run"), "the editor has no configuration to read");
		}

		const auto after = args_.after.has_value() ? toByteString(*args_.after) : String {};
		const auto name = args_.name.has_value() ? toByteString(*args_.name) : String {};
		writeSettings(out_, settingsTable(), engine->getConfig(), name, after, args_.limit);
		return cli::Outcome::eOk;
	}
}
