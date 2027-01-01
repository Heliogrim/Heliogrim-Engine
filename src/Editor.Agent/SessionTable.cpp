#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#endif

/**/

#include "SessionTable.hpp"

#include "CleanText.hpp"

import Engine.Common;
import std;

using namespace hg::editor::agent;
using namespace hg;

ref<const AgentSession> SessionTable::open(const StringView clientName_, const PermissionLevel granted_) {

	std::array<unsigned char, 32> bytes {};
	#if defined(_WIN32)
	const auto status = BCryptGenRandom(
		nullptr,
		bytes.data(),
		static_cast<ULONG>(bytes.size()),
		BCRYPT_USE_SYSTEM_PREFERRED_RNG
	);
	if (not BCRYPT_SUCCESS(status)) {
		::hg::panic("no random bytes for a session token");
	}
	#else
	::hg::panic("sessions are not available on this platform");
	#endif

	auto token = String {};
	for (const auto byte : bytes) {
		std::format_to(std::back_inserter(token), "{:02x}", byte);
	}

	auto name = cleanText(clientName_);
	if (name.empty()) {
		name = defaultClientName;
	}

	return _sessions.emplace_back(
		SessionToken { std::move(token) },
		static_cast<SessionNumber>(_sessions.size() + 1),
		std::move(name),
		granted_,
		std::chrono::system_clock::now()
	);
}

ptr<const AgentSession> SessionTable::find(const StringView token_) const noexcept {
	const auto session = std::ranges::find_if(
		_sessions,
		[token_](ref<const AgentSession> session_) { return session_.token.value() == token_; }
	);
	return session == _sessions.end() ? nullptr : std::addressof(*session);
}
