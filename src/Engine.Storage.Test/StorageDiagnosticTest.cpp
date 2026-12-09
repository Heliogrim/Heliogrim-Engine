#include "pch.h"

/**/

#include <Engine.Storage.System/StorageDiagnostic.hpp>

import Engine.Diagnostics;
import Engine.IO.Dispatcher;
import Engine.Reflect.Utils;

using namespace hg::engine::storage;
using namespace hg;
using namespace hg::engine;

namespace StorageModule {
	namespace {
		diag::Location here() {
			return diag::AssetPath { "asset://a/b", "rec" };
		}

		void expectMapped(ref<const diag::Diagnostic> d_, const u32 number_, const StringView note_) {
			ASSERT_NE(d_.code(), nullptr);
			EXPECT_EQ(d_.code()->code.number, number_);
			ASSERT_TRUE(d_.primary().is<diag::AssetPath>());
			EXPECT_EQ(d_.primary().as<diag::AssetPath>().url, "asset://a/b");
			ASSERT_EQ(d_.notes().size(), 1uz);
			EXPECT_EQ(d_.notes().front(), note_);
		}
	}

	TEST(StorageDiagnostic, AccessErrorIsSto7) {
		expectMapped(toDiagnostic(AccessError { "locked" }, here()), 7, "locked");
	}

	TEST(StorageDiagnostic, IoFailuresAreSto8) {
		expectMapped(toDiagnostic(std::runtime_error { "boom" }, here()), 8, "boom");
		const std::system_error sys { std::make_error_code(std::errc::io_error), "sys" };
		expectMapped(toDiagnostic(sys, here()), 8, sys.what());
	}

	TEST(StorageDiagnostic, CommitIoKindIsSto8) {
		const io::CommitError error { .kind = io::CommitError::Kind::eDiskFull, .path = "x.imp" };
		expectMapped(toDiagnostic(error, here()), 8, "commit failed (disk-full) at `x.imp`");
	}

	TEST(StorageDiagnostic, CommitLockedIsSto7) {
		const io::CommitError error { .kind = io::CommitError::Kind::eLocked, .path = "x.imp" };
		expectMapped(toDiagnostic(error, here()), 7, "commit failed (locked) at `x.imp`");
	}

	TEST(StorageDiagnostic, CommitRefusedIsSerSaveRefused) {
		const io::CommitError error { .kind = io::CommitError::Kind::eRefused, .path = "x.imp" };
		const auto d = toDiagnostic(error, here());
		EXPECT_NE(diag::render(d).find("SER0013"), String::npos);
		EXPECT_TRUE(d.primary().is<diag::AssetPath>());
		EXPECT_TRUE(d.notes().empty());
	}

	TEST(StorageDiagnostic, InvalidRequestsAreSto9) {
		expectMapped(toDiagnostic(std::invalid_argument { "url" }, here()), 9, "url");
		expectMapped(toDiagnostic(std::out_of_range { "range" }, here()), 9, "range");
		expectMapped(toDiagnostic(IllegalArgumentError { "arg" }, here()), 9, "arg");
		expectMapped(toDiagnostic(IllegalTypeError { "type" }, here()), 9, "type");
	}

	TEST(StorageDiagnostic, BadAllocIsSto10) {
		const auto d = toDiagnostic(std::bad_alloc {}, here());
		ASSERT_NE(d.code(), nullptr);
		EXPECT_EQ(d.code()->code.number, 10u);
		EXPECT_TRUE(d.primary().is<diag::AssetPath>());
	}

	TEST(StorageDiagnostic, VariantVisitsTheHeldAlternative) {
		const Variant<std::invalid_argument, AccessError, std::bad_alloc> error { AccessError { "locked" } };
		expectMapped(toDiagnostic(error, here()), 7, "locked");
	}

	TEST(StorageDiagnostic, RenderPinsCodeLocationAndNote) {
		EXPECT_EQ(
			diag::render(toDiagnostic(AccessError { "locked" }, here())),
			"error[STO0007]: storage access denied\n"
			"  --> asset asset://a/b#rec\n"
			"  = note: locked\n"
		);
	}
}
