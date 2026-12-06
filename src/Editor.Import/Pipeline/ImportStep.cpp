#include "ImportStep.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

void hg::editor::import::reject(
	ref<StepContext> ctx_,
	ref<const PartKey> key_,
	mref<engine::diag::Diagnostic> diagnostic_
) {
	assertd(
		std::ranges::any_of(ctx_.scene.meshes, [&](auto& p_) { return p_.key == key_; }) ||
		std::ranges::any_of(ctx_.scene.skins, [&](auto& p_) { return p_.key == key_; }) ||
		std::ranges::any_of(ctx_.scene.images, [&](auto& p_) { return p_.key == key_; })
	);
	ctx_.rejected.insert(key_);
	ctx_.sink.emit(std::move(diagnostic_));
}
