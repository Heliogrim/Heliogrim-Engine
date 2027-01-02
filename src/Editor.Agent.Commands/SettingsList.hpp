#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Agent;
import Engine.Common;
import Engine.Config;
import std;
#endif

namespace hg::editor::agent {
	using SettingKey = std::variant<
		engine::cfg::AudioConfigProperty,
		engine::cfg::EditorConfigProperty,
		engine::cfg::PhysicsConfigProperty,
		engine::cfg::ProjectConfigProperty,
		engine::cfg::RenderConfigProperty,
		engine::cfg::SchedulerConfigProperty,
		StringView
	>;

	struct Setting {
		StringView name;
		StringView type;
		SettingKey key;
		/* The value never leaves the editor through this interface. */
		bool secret;
		StringView description;
	};

	/* Engine.Config keeps hashed keys only, so a setting that is not listed here is never shown. */
	[[nodiscard]] std::span<const Setting> settingsTable();

	/* The values of the secret settings, only to keep them out of other output. */
	[[nodiscard]] Vector<String> secretValues(std::span<const Setting> table_, ref<const engine::Config> config_);

	/* ASCII case, slash direction, repeated and trailing separators folded. */
	[[nodiscard]] String foldedPath(const StringView text_);

	void writeSettings(
		ref<CommandOutput> out_,
		std::span<const Setting> table_,
		ref<const engine::Config> config_,
		const StringView name_,
		const StringView after_,
		const u32 limit_
	);
}
