module;

#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <system_error>

module Tool.Lint;

import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg::tool::lint;
using namespace hg::engine;
using namespace hg;

namespace {
	[[nodiscard]] bool holds(ref<const std::filesystem::path> path_, const StringView bytes_);
}

Result<void, diag::Diagnostic> hg::tool::lint::replaceFile(
	ref<const std::filesystem::path> path_,
	const StringView bytes_,
	const Opt<StringView> original_
) {
	const auto fail = [&path_](const StringView reason_) {
		return Unexpected<diag::Diagnostic> {
			diag::Diagnostic::error(
				codes::lint("file-write"),
				std::format("{} cannot be written: {}", cli::quoted(path_), reason_)
			)
		};
	};

	auto ec = std::error_code {};
	// a rename onto a link would replace the link and keep the old text in the file it names
	auto target = path_;
	if (isLink(path_)) {
		if (original_.has_value()) {
			return fail("it is a link");
		}

		target = std::filesystem::canonical(path_, ec);
		if (ec) {
			return fail(ec.message());
		}
	}

	const auto status = std::filesystem::status(target, ec);
	const auto exists = std::filesystem::exists(status);
	// none is an error, a file which is not there has a type of its own
	if (status.type() == std::filesystem::file_type::none) {
		return fail(ec.message());
	}

	// a rename replaces a read-only file on POSIX
	if (exists && (status.permissions() & std::filesystem::perms::owner_write) == std::filesystem::perms::none) {
		return fail("it is read-only");
	}

	// a rename would leave the other names of the file with the old text
	if (original_.has_value()) {
		const auto links = std::filesystem::hard_link_count(target, ec);
		if (ec) {
			return fail(ec.message());
		}

		if (links > 1) {
			return fail("it has more than one hard link");
		}
	}

	/**/

	auto temporary = target;
	temporary += std::format(".{:08x}.tmp", std::random_device {}());
	auto file = std::ofstream { temporary, std::ios::binary | std::ios::noreplace };
	if (not file) {
		return fail("no temporary file can be created beside it");
	}

	file.write(bytes_.data(), static_cast<std::streamsize>(bytes_.size()));
	file.close();

	auto reason = String { "the write failed" };
	if (file) {
		if (exists) {
			std::filesystem::permissions(temporary, status.permissions(), ec);
			if (ec) {
				const auto message = ec.message();
				std::filesystem::remove(temporary, ec);
				return fail(message);
			}
		}

		// as late as possible, so that a save of an editor meanwhile is not lost
		if (original_.has_value() && not holds(target, *original_)) {
			std::filesystem::remove(temporary, ec);
			return fail("it changed while it was being formatted");
		}

		std::filesystem::rename(temporary, target, ec);
		if (not ec) {
			return {};
		}

		reason = ec.message();
	}

	std::filesystem::remove(temporary, ec);
	return fail(reason);
}

bool hg::tool::lint::isLink(ref<const std::filesystem::path> path_) {
	auto ec = std::error_code {};
	return std::filesystem::is_symlink(std::filesystem::symlink_status(path_, ec));
}

/**/

namespace {
	bool holds(ref<const std::filesystem::path> path_, const StringView bytes_) {
		auto file = std::ifstream { path_, std::ios::binary };
		const auto current = String { std::istreambuf_iterator<char> { file }, {} };
		return file.good() && StringView { current.data(), current.size() } == bytes_;
	}
}
