#pragma once

#include "CommandEntry.hpp"
#include "CommandOutput.hpp"
#include "PermissionLevel.hpp"
#include "SafePoint.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Agent.Protocol;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::editor::agent {
	class CommandRegistry {
	public:
		using this_type = CommandRegistry;

		constexpr static StringView programName = "Heliogrim-Tool.Agent";

	public:
		explicit CommandRegistry(SafePoint safePoint_);

	private:
		SafePoint _safePoint;
		Vector<CommandEntry> _entries;

	public:
		/* Handler: Result<cli::Outcome, diag::Diagnostic> (ref<const Args>, ref<CommandOutput>) */
		template <const auto& Command_, auto Handler_>
		void add(const PermissionLevel level_, const bool needsSafePoint_ = true) {
			_entries.emplace_back(
				Command_.name,
				Command_.help,
				engine::cli::helpText(programName, Command_),
				level_,
				needsSafePoint_,
				&this_type::invoke<Command_, Handler_>
			);
		}

		/** tokens_ begin with the command name. */
		[[nodiscard]] RunResult run(const PermissionLevel granted_, const std::span<const StringView> tokens_) const;

	private:
		template <const auto& Command_, auto Handler_>
		[[nodiscard]] static RunResult invoke(
			const std::span<const StringView> tokens_,
			ref<const SafePoint> safePoint_
		) {

			const auto parsed = engine::cli::parse(Command_, tokens_);
			if (not parsed.has_value()) {
				return rejected(parsed.error(), Command_.name);
			}

			auto output = CommandOutput {};
			auto outcome = Opt<Result<engine::cli::Outcome, engine::diag::Diagnostic>> {};
			safePoint_([&] { outcome.emplace(Handler_(parsed->args(), output)); });

			auto json = false;
			if constexpr (requires { parsed->args().format; }) {
				json = parsed->args().format == engine::cli::Format::eJson;
			}
			return finished(outcome, parsed->warnings(), output, json);
		}

		[[nodiscard]] static RunResult rejected(
			ref<const engine::diag::Diagnostic> diagnostic_,
			const StringView command_
		);

		[[nodiscard]] static RunResult finished(
			ref<const Opt<Result<engine::cli::Outcome, engine::diag::Diagnostic>>> outcome_,
			const std::span<const engine::diag::Diagnostic> warnings_,
			ref<const CommandOutput> output_,
			const bool json_
		);
	};
}
