#include "pch.h"

/**/

#include <span>

#include "Capture.hpp"
#include "Editor.Main/Arguments.hpp"

import Engine.Cli;
import Engine.Common;
import std;

using namespace hg::editor;
using namespace hg::engine::cli;
using namespace hg;

namespace hg::test {
	namespace {
		struct ParsedEditor {
			// the exit code, absent when the editor would go on to start
			Optional<int> code;
			u32 trace;
			String out;
			String err;
		};

		ParsedEditor parseEditor(const Vector<StringView> tokens_);

		void expectTrace(const Vector<StringView> tokens_, const u32 trace_);

		void expectRejected(const Vector<StringView> tokens_, const StringView problem_);
	}

	TEST(EditorArguments, NoArgumentsRecordNothing) {
		expectTrace({}, 0u);
	}

	TEST(EditorArguments, TraceWithinRange) {
		expectTrace({ "--trace=0" }, 0u);
		expectTrace({ "--trace=5" }, 5u);
		expectTrace({ "--trace", "3600" }, 3600u);
	}

	TEST(EditorArguments, BadArgumentsExitWithTwo) {
		expectRejected({ "--trace=3601" }, "--trace");
		expectRejected({ "--trace=abc" }, "`abc`");
		expectRejected({ "--trace=-1" }, "--trace");
		expectRejected({ "--trce=5" }, "`--trce`");
		expectRejected({ "file" }, "`file`");
	}

	TEST(EditorArguments, HelpExitsWithZero) {
		const auto parsed = parseEditor({ "--help" });
		EXPECT_EQ(parsed.code, 0);
		EXPECT_EQ(parsed.out, helpText("Heliogrim-Editor", editorCommand));
		EXPECT_EQ(parsed.err, "");
	}

	/**/

	namespace {
		ParsedEditor parseEditor(const Vector<StringView> tokens_) {
			const Capture out {};
			const Capture err {};

			const auto parsed = parseCommandLine(
				tokens_,
				"Heliogrim-Editor",
				editorCommand,
				Streams { nullptr, out.handle, err.handle }
			);
			if (not parsed.has_value()) {
				return { parsed.error(), 0u, out.text(), err.text() };
			}

			return { {}, parsed->args().trace, out.text(), err.text() };
		}

		void expectTrace(const Vector<StringView> tokens_, const u32 trace_) {
			const auto parsed = parseEditor(tokens_);
			EXPECT_FALSE(parsed.code.has_value()) << parsed.err;
			EXPECT_EQ(parsed.trace, trace_);
			EXPECT_EQ(parsed.out, "");
			EXPECT_EQ(parsed.err, "");
		}

		void expectRejected(const Vector<StringView> tokens_, const StringView problem_) {
			const auto parsed = parseEditor(tokens_);
			EXPECT_EQ(parsed.code, 2) << parsed.err;
			EXPECT_EQ(parsed.out, "");
			EXPECT_NE(parsed.err.find(problem_), String::npos) << parsed.err;
			EXPECT_NE(parsed.err.find("Try 'Heliogrim-Editor --help'."), String::npos) << parsed.err;
		}
	}
}
