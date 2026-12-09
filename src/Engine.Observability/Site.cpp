module;
module Engine.Observability;

import std;
import Engine.Common;

import Engine.Diagnostics;
import Engine.Logging;

import :Codes;
import :Site;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::engine::obs {
	namespace {
		constexpr std::size_t arenaBytes = 64uz * 1024uz;
		constexpr std::size_t maxSites = 2048uz;

		constinit concurrent::SpinMutex lock {};
		char arena[arenaBytes] {};
		std::size_t arenaUsed = 0uz;
		SpanSite sites[maxSites] {};
		std::size_t siteCount = 0uz;
		bool arenaFullReported = false;

		constexpr SpanSite fallback { "<unregistered>" };
	}
}

ref<const SpanSite> hg::engine::obs::registerSite(const std::string_view name_) {
	// Names are C strings: cut at the first NUL so interning compares what is stored.
	const auto name = name_.substr(0uz, name_.find('\0'));

	concurrent::SpinLock guard { lock };

	const auto found = FindIf(sites, sites + siteCount, [&](ref<const SpanSite> site_) { return std::string_view { site_.name } == name; });
	if (found != sites + siteCount) {
		return *found;
	}

	if (siteCount >= maxSites || arenaUsed + name.size() + 1uz > arenaBytes) {
		if (not std::exchange(arenaFullReported, true)) {
			const auto& info = codes::obs("name-arena-full");
			const diag::Diagnostic warning = diag::Diagnostic::warning(info, String { info.summary });
			Logger::warn(diag::render(warning));
		}
		return fallback;
	}

	auto* const dst = arena + arenaUsed;
	std::memcpy(dst, name.data(), name.size());
	dst[name.size()] = '\0';
	arenaUsed += name.size() + 1uz;

	sites[siteCount] = SpanSite { dst };
	return sites[siteCount++];
}
