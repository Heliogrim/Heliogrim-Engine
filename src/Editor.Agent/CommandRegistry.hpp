#pragma once

#include "CommandContext.hpp"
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
		explicit CommandRegistry(SafePoint safePoint_, String projectRoot_ = {});

	private:
		SafePoint _safePoint;
		Vector<CommandEntry> _entries;
		String _projectRoot;

	public:
		/* Handler: Result<cli::Outcome, diag::Diagnostic> (ref<const Args>, ref<CommandOutput>[, ref<const CommandContext>]) */
		template <const auto& Command_, auto Handler_>
		void add(const PermissionLevel level_, const bool needsSafePoint_ = true) {
			_entries.emplace_back(
				Command_.name,
				Command_.help,
				engine::cli::helpText(programName, Command_),
				engine::cli::helpEntries(Command_),
				level_,
				needsSafePoint_,
				&this_type::invoke<Command_, Handler_>
			);
		}

		/** The registered commands in the order they were added. */
		[[nodiscard]] std::span<const CommandEntry> entries() const& noexcept;

		std::span<const CommandEntry> entries() const&& = delete;

		/** The client name of a `connect` request; arguments_ follow the command name. */
		[[nodiscard]] static Result<String, RunResult> parseConnect(const std::span<const StringView> arguments_);

		/** tokens_ begin with the command name. */
		[[nodiscard]] RunResult run(
			const PermissionLevel granted_,
			const std::span<const StringView> tokens_,
			const StringView clientName_ = {}
		) const;

	private:
		template <const auto& Command_, auto Handler_>
		[[nodiscard]] static RunResult invoke(
			const std::span<const StringView> tokens_,
			ref<const SafePoint> safePoint_,
			ref<const CommandContext> context_
		) {

			const auto parsed = engine::cli::parse(Command_, tokens_);
			if (not parsed.has_value()) {
				return rejected(parsed.error(), Command_.name);
			}

			auto output = CommandOutput {};
			auto outcome = Opt<Result<engine::cli::Outcome, engine::diag::Diagnostic>> {};
			safePoint_(
				[&] {
					if constexpr (requires { Handler_(parsed->args(), output, context_); }) {
						outcome.emplace(Handler_(parsed->args(), output, context_));

					} else {
						outcome.emplace(Handler_(parsed->args(), output));
					}
				}
			);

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
