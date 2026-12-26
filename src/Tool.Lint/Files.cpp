module;

#include <algorithm>
#include <filesystem>
#include <format>
#include <span>
#include <system_error>
#include <utility>
#include <Engine.Common/String/Utf8String.hpp>

module Tool.Lint;

import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg::tool::lint;
using namespace hg::engine;
using namespace hg;

namespace {
	[[nodiscard]] bool isSource(ref<const std::filesystem::path> path_);

	void addFailure(
		ref<FileList> list_,
		ref<const diag::DiagnosticCodeInfo> code_,
		ref<const std::filesystem::path> path_,
		const StringView reason_
	);

	void addFile(ref<FileList> list_, ref<const std::filesystem::path> path_, ref<const std::filesystem::path> base_);

	void walk(ref<FileList> list_, ref<const std::filesystem::path> directory_, ref<const std::filesystem::path> base_);

	void visit(
		ref<FileList> list_,
		ref<const std::filesystem::path> path_,
		ref<const std::filesystem::path> base_,
		const bool listed_
	);
}

FileList hg::tool::lint::listFiles(
	const std::span<const std::filesystem::path> named_,
	const std::span<const std::filesystem::path> listed_
) {
	auto list = FileList {};
	auto ec = std::error_code {};
	auto base = std::filesystem::current_path(ec);
	if (not ec) {
		base = std::filesystem::weakly_canonical(base, ec);
	}

	for (const auto& path : named_) {
		visit(list, path, base, false);
	}

	for (const auto& path : listed_) {
		visit(list, path, base, true);
	}

	// a link sorts before its target, so that it stays and `format` refuses it
	std::ranges::sort(
		list.files,
		[](ref<const SourceFile> lhs_, ref<const SourceFile> rhs_) {
			return lhs_.shown != rhs_.shown ? lhs_.shown < rhs_.shown : isLink(lhs_.path) && not isLink(rhs_.path);
		}
	);
	const auto duplicates = std::ranges::unique(list.files, {}, &SourceFile::shown);
	list.files.erase(duplicates.begin(), duplicates.end());
	return list;
}

Vector<Line> hg::tool::lint::toLines(const StringView text_) {
	auto rest = text_;
	if (rest.starts_with("\xEF\xBB\xBF")) {
		rest.remove_prefix(3);
	}

	auto lines = Vector<Line> {};
	for (auto number = u32 { 1 }; not rest.empty(); ++number) {
		const auto end = rest.find('\n');
		auto line = rest.substr(0, end);
		rest.remove_prefix(end == StringView::npos ? rest.size() : end + 1);
		if (line.ends_with('\r')) {
			line.remove_suffix(1);
		}

		if (not line.empty()) {
			lines.push_back(Line { number, line });
		}
	}

	return lines;
}

/**/

namespace {
	bool isSource(ref<const std::filesystem::path> path_) {
		constexpr static Array<StringView, 6> extensions { ".cpp", ".h", ".hpp", ".inl", ".ixx", ".ccm" };
		const auto extension = path_.extension();
		const auto lower = [](const auto c_) { return c_ >= 'A' && c_ <= 'Z' ? c_ - 'A' + 'a' : +c_; };
		return std::ranges::any_of(
			extensions,
			[&](const StringView known_) { return std::ranges::equal(extension.native(), known_, {}, lower); }
		);
	}

	void addFailure(
		ref<FileList> list_,
		ref<const diag::DiagnosticCodeInfo> code_,
		ref<const std::filesystem::path> path_,
		const StringView reason_
	) {
		// the name can come from a list, so it is escaped
		list_.failures.push_back(
			diag::Diagnostic::error(code_, std::format("{}: {}", cli::quoted(path_), reason_))
		);
	}

	void addFile(ref<FileList> list_, ref<const std::filesystem::path> path_, ref<const std::filesystem::path> base_) {
		auto ec = std::error_code {};
		const auto canonical = std::filesystem::weakly_canonical(path_, ec);
		if (ec) {
			addFailure(list_, codes::lint("unreadable-path"), path_, ec.message());
			return;
		}

		auto shown = canonical.lexically_relative(base_);
		if (shown.empty() || *shown.begin() == "..") {
			shown = canonical;
		}

		const auto name = toUtf8(shown);
		if (not name.has_value()) {
			addFailure(list_, codes::lint("invalid-path"), path_, "the name is not valid Unicode");
			return;
		}

		list_.files.push_back(SourceFile { toByteString(*name), path_ });
	}

	void walk(ref<FileList> list_, ref<const std::filesystem::path> directory_, ref<const std::filesystem::path> base_) {
		// one iterator per directory, so that a failure does not end the walk
		auto pending = Vector<std::filesystem::path> { directory_ };
		while (not pending.empty()) {
			const auto directory = std::move(pending.back());
			pending.pop_back();

			auto ec = std::error_code {};
			auto entries = std::filesystem::directory_iterator { directory, ec };
			for (; not ec && entries != std::filesystem::directory_iterator {}; entries.increment(ec)) {
				// the type of the entry itself: a link or a junction is no directory here, so it is not followed
				auto typeError = std::error_code {};
				const auto type = entries->symlink_status(typeError).type();
				if (not typeError && type == std::filesystem::file_type::directory) {
					pending.push_back(entries->path());

				} else if (not typeError && type == std::filesystem::file_type::regular && isSource(entries->path())) {
					addFile(list_, entries->path(), base_);
				}

				if (typeError) {
					addFailure(list_, codes::lint("unreadable-path"), entries->path(), typeError.message());
				}
			}

			if (ec) {
				addFailure(list_, codes::lint("unreadable-path"), directory, ec.message());
			}
		}
	}

	void visit(
		ref<FileList> list_,
		ref<const std::filesystem::path> path_,
		ref<const std::filesystem::path> base_,
		const bool listed_
	) {
		auto ec = std::error_code {};
		const auto status = std::filesystem::status(path_, ec);
		if (status.type() == std::filesystem::file_type::not_found) {
			if (listed_) {
				++list_.missing;

			} else {
				addFailure(list_, codes::lint("missing-path"), path_, "there is no such file or directory");
			}

		} else if (ec) {
			addFailure(list_, codes::lint("unreadable-path"), path_, ec.message());

		} else if (std::filesystem::is_directory(status)) {
			walk(list_, path_, base_);

		} else if (isSource(path_)) {
			addFile(list_, path_, base_);

		} else if (not listed_) {
			addFailure(list_, codes::lint("not-a-source"), path_, "it is not a source file");
		}
	}
}
