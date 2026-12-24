module;

#include <bit>
#include <filesystem>
#include <format>
#include <span>
#include <utility>
#include <Engine.Common/String/Utf8String.hpp>

module Engine.Cli;

import Engine.Common;
import Engine.Diagnostics;

import :Text;

using namespace hg::engine::cli;
using namespace hg::engine;
using namespace hg;

namespace {
	/* a value in its own token may start with `-` only as `-` itself or as a number */
	[[nodiscard]] bool isSeparateValue(const StringView token_) noexcept;

	[[nodiscard]] String label(ref<const ParameterSlot> slot_);

	[[nodiscard]] Opt<size_t> findOption(const std::span<const ParameterSlot> slots_, const StringView name_) noexcept;

	[[nodiscard]] diag::Diagnostic unknownOption(const std::span<const ParameterSlot> slots_, const StringView name_);

	[[nodiscard]] diag::Diagnostic fail(ref<const diag::DiagnosticCodeInfo> code_, String message_);

	[[nodiscard]] Opt<diag::Diagnostic> checkConditions(
		const std::span<const ParameterSlot> slots_,
		const ptr<const void> args_,
		const std::span<const size_t> counts_
	);
}

Opt<diag::Diagnostic> hg::engine::cli::consume(
	const std::span<const ParameterSlot> slots_,
	const ptr<void> args_,
	const std::span<const StringView> tokens_,
	ref<Vector<diag::Diagnostic>> warnings_
) {
	auto counts = Vector<size_t>(slots_.size());
	auto inputClaimed = false;
	auto outputClaimed = false;
	auto optionsEnded = false;
	auto nextPositional = size_t { 0 };

	for (auto i = size_t { 0 }; i < tokens_.size(); ++i) {
		const auto token = tokens_[i];
		if (not optionsEnded && token == "--") {
			optionsEnded = true;
			continue;
		}

		auto index = size_t { 0 };
		auto value = token;
		if (not optionsEnded && token.starts_with("--")) {
			const auto split = token.find('=');
			const auto name = token.substr(2, split == StringView::npos ? StringView::npos : split - 2);

			const auto found = findOption(slots_, name);
			if (not found.has_value()) {
				return unknownOption(slots_, name);
			}

			index = *found;

			const auto& slot = slots_[index];
			if (not slot.repeated && counts[index] > 0) {
				return fail(codes::cli("duplicate-option"), std::format("{} is given twice", label(slot)));
			}

			if (slot.form == ValueForm::eFlag) {
				if (split != StringView::npos) {
					return fail(codes::cli("unexpected-value"), std::format("{} takes no value", label(slot)));
				}

				value = {};

			} else if (split != StringView::npos) {
				value = token.substr(split + 1);

			} else if (i + 1 < tokens_.size() && isSeparateValue(tokens_[i + 1])) {
				value = tokens_[++i];

			} else {
				return diag::Diagnostic::error(codes::cli("missing-value"), std::format("{} needs a value", label(slot)))
					.note("a value that starts with `-` is written as `--name=value`");
			}

		} else if (not optionsEnded && token.size() > 1 && token.front() == '-') {
			return fail(codes::cli("unknown-option"), std::format("unknown option `{}`", escaped(token)));

		} else {
			while (nextPositional < slots_.size() && slots_[nextPositional].kind != ParameterKind::ePositional) {
				++nextPositional;
			}
			if (nextPositional == slots_.size()) {
				return fail(codes::cli("unexpected-argument"), std::format("unexpected argument `{}`", escaped(token)));
			}

			index = nextPositional;
			if (not slots_[index].repeated) {
				++nextPositional;
			}
		}

		/**/

		const auto& slot = slots_[index];
		if (counts[index] == slot.maxCount) {
			return fail(
				codes::cli("out-of-range"),
				std::format("{} takes {} values", label(slot), bounds(slot.minCount, slot.maxCount))
			);
		}

		if (value == "-") {
			if (slot.form == ValueForm::ePath) {
				return diag::Diagnostic::error(
					codes::cli("not-a-pipe-parameter"),
					std::format("{} cannot use stdin or stdout", label(slot))
				).note("write `./-` for a file named `-`");
			}

			if (slot.form == ValueForm::eInput || slot.form == ValueForm::eOutput) {
				const auto input = slot.form == ValueForm::eInput;
				if (std::exchange(input ? inputClaimed : outputClaimed, true)) {
					return fail(
						codes::cli("duplicate-stream"),
						std::format("{}: {} is already in use", label(slot), input ? "stdin" : "stdout")
					);
				}
			}
		}

		/**/

		const auto stored = slot.store(slot.parameter, args_, value, counts[index] == 0);
		if (stored.conversion == Conversion::eInvalid) {
			auto message = std::format("{}: `{}` is not a valid value", label(slot), escaped(value));
			if (stored.allowed.empty()) {
				return fail(codes::cli("invalid-value"), std::move(message));
			}

			return diag::Diagnostic::error(codes::cli("invalid-value"), std::move(message))
				.note(std::format("accepted values are {}", stored.allowed));
		}

		if (stored.conversion == Conversion::eOutOfRange) {
			return fail(
				codes::cli("out-of-range"),
				std::format("{}: `{}` is outside the limits, allowed is {}", label(slot), escaped(value), stored.allowed)
			);
		}

		if (stored.conversion == Conversion::eClamped) {
			warnings_.push_back(
				diag::Diagnostic::warning(
					codes::cli("value-clamped"),
					std::format("{}: {} is outside the limits of {}, using {}", label(slot), escaped(value), stored.allowed, stored.used)
				)
			);
		}

		++counts[index];
	}

	return checkConditions(slots_, args_, counts);
}

bool hg::engine::cli::readValue(const StringView token_, ref<Utf8String> value_) {
	auto text = fromByteString(token_);
	if (not text.has_value()) {
		return false;
	}

	value_ = std::move(*text);
	return true;
}

bool hg::engine::cli::readValue(const StringView token_, ref<std::filesystem::path> value_) {
	auto text = Utf8String {};
	if (token_.empty() || not readValue(token_, text)) {
		return false;
	}

	auto path = pathFromUtf8(text);
	if (not path.has_value()) {
		return false;
	}

	value_ = std::move(*path);
	return true;
}

bool hg::engine::cli::readValue(const StringView token_, ref<InputPath> value_) {
	value_.standard = token_ == "-";
	return value_.standard || readValue(token_, value_.path);
}

bool hg::engine::cli::readValue(const StringView token_, ref<OutputPath> value_) {
	value_.standard = token_ == "-";
	return value_.standard || readValue(token_, value_.path);
}

bool hg::engine::cli::wantsHelp(const std::span<const StringView> tokens_) noexcept {
	for (const auto token : tokens_) {
		if (token == "--") {
			break;
		}

		if (token == "-h" || token == "--help") {
			return true;
		}
	}
	return false;
}

/**/

namespace {
	bool isSeparateValue(const StringView token_) noexcept {
		if (not token_.starts_with('-') || token_.size() == 1) {
			return true;
		}

		return (token_[1] >= '0' && token_[1] <= '9') || token_[1] == '.';
	}

	String label(ref<const ParameterSlot> slot_) {
		return std::format("`{}{}`", slot_.kind == ParameterKind::eOption ? "--" : "", slot_.name);
	}

	Opt<size_t> findOption(const std::span<const ParameterSlot> slots_, const StringView name_) noexcept {
		const auto found = FindIf(slots_, [name_](ref<const ParameterSlot> slot_) {
			return slot_.kind == ParameterKind::eOption && slot_.name == name_;
		});
		if (found == slots_.end()) {
			return None;
		}

		return static_cast<size_t>(found - slots_.begin());
	}

	diag::Diagnostic unknownOption(const std::span<const ParameterSlot> slots_, const StringView name_) {
		auto known = Vector<StringView> {};
		for (const auto& slot : slots_) {
			if (slot.kind == ParameterKind::eOption) {
				known.push_back(slot.name);
			}
		}

		auto message = std::format("unknown option `--{}`", escaped(name_));
		if (const auto hint = nearest(name_, known)) {
			return diag::Diagnostic::error(codes::cli("unknown-option"), std::move(message))
				.note(std::format("did you mean `--{}`?", *hint));
		}

		return fail(codes::cli("unknown-option"), std::move(message));
	}

	diag::Diagnostic fail(ref<const diag::DiagnosticCodeInfo> code_, String message_) {
		return diag::Diagnostic::error(code_, std::move(message_));
	}

	Opt<diag::Diagnostic> checkConditions(
		const std::span<const ParameterSlot> slots_,
		const ptr<const void> args_,
		const std::span<const size_t> counts_
	) {
		auto given = u64 { 0 };
		for (auto i = size_t { 0 }; i < slots_.size(); ++i) {
			given |= u64 { counts_[i] > 0 } << i;
		}

		const auto first = [slots_](const u64 mask_) { return label(slots_[static_cast<size_t>(std::countr_zero(mask_))]); };

		for (auto i = size_t { 0 }; i < slots_.size(); ++i) {
			const auto& slot = slots_[i];

			if (counts_[i] == 0) {
				if (slot.required) {
					return fail(codes::cli("missing-argument"), std::format("{} is required", label(slot)));
				}

				if (const auto by = slot.requiredBy(slot.parameter, args_); by != 0) {
					return fail(
						codes::cli("missing-argument"),
						std::format("{} is required by the value of {}", label(slot), first(by))
					);
				}

				continue;
			}

			if (counts_[i] < slot.minCount) {
				return fail(
					codes::cli("out-of-range"),
					std::format("{} takes {} values", label(slot), bounds(slot.minCount, slot.maxCount))
				);
			}

			if (const auto missing = slot.needs & ~given; missing != 0) {
				return fail(codes::cli("missing-requirement"), std::format("{} requires {}", label(slot), first(missing)));
			}

			if (const auto excluded = slot.conflicts & given; excluded != 0) {
				return fail(
					codes::cli("conflicting-options"),
					std::format("{} cannot be combined with {}", label(slot), first(excluded))
				);
			}
		}

		// after the loop, because a default can take a stream too
		for (const auto form : { ValueForm::eInput, ValueForm::eOutput }) {
			auto user = Opt<size_t> {};
			for (auto i = size_t { 0 }; i < slots_.size(); ++i) {
				const auto count = slots_[i].form == form ? slots_[i].streams(args_) : 0;
				if (count == 0) {
					continue;
				}

				if (user.has_value() || count > 1) {
					const auto by = user.has_value() ? std::format(" by {}", label(slots_[*user])) : String {};
					return fail(
						codes::cli("duplicate-stream"),
						std::format(
							"{}: {} is already in use{}",
							label(slots_[i]),
							form == ValueForm::eInput ? "stdin" : "stdout",
							by
						)
					);
				}

				user = i;
			}
		}
		return None;
	}
}
