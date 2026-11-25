#include "BlockRegistry.hpp"

import Engine.Asserts;
import Engine.Diagnostics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

BlockRegistry::BlockRegistry() = default;

BlockRegistry::~BlockRegistry() = default;

Result<void, engine::diag::Diagnostic> BlockRegistry::add(uptr<EffectBlock> block_) {
	::hg::assertrt(block_ != nullptr);
	Declaration declaration {};
	BlockBuilder builder { declaration };
	block_->declare(builder);

	for (const auto& feature : declaration.provides) {
		const auto found = _providers.find(feature);
		if (found != _providers.end()) {
			return diag::Diagnostic::error(
					codes::rg("duplicate-provider"),
					std::format("blocks '{}' and '{}' both provide feature '{}'", found->second->name(), block_->name(), feature.name)
				)
				.note("a feature has exactly one provider, register one of the blocks");
		}
	}

	const nmpt<const EffectBlock> provider { block_.get() };
	for (const auto& feature : declaration.provides) {
		_providers.emplace(feature, provider);
	}
	_blocks.push_back(std::move(block_));
	return Expected<void> {};
}

nmpt<const EffectBlock> BlockRegistry::provider(FeatureId feature_) const {
	const auto found = _providers.find(feature_);
	return found != _providers.end() ? found->second : nmpt<const EffectBlock> {};
}
