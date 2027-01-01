#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <sddl.h>
#endif

/**/

#include "UserSid.hpp"

import Engine.Common;
import std;

using namespace hg;

Opt<String> hg::editor::agent::currentUserSid() {

	auto result = Opt<String> {};

	#if defined(_WIN32)
	auto token = HANDLE {};
	if (not OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
		return result;
	}

	alignas(TOKEN_USER) std::byte buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
	auto size = DWORD {};
	auto text = LPSTR {};
	if (
		GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size) &&
		ConvertSidToStringSidA(reinterpret_cast<ptr<const TOKEN_USER>>(buffer)->User.Sid, &text)
	) {
		result.emplace(text);
		LocalFree(text);
	}
	CloseHandle(token);
	#endif

	return result;
}
