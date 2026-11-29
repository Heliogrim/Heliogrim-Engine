#include "BlockBuilder.hpp"

import Engine.Asserts;
import Engine.Diagnostics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

SlotBuilder::SlotBuilder(ref<Declaration> declaration_, const SlotId slot_) noexcept :
	_declaration(std::addressof(declaration_)),
	_slot(slot_) {}

BlockBuilder::BlockBuilder(ref<Declaration> declaration_) :
	GroupBuilder(declaration_) {}

BlockBuilder::~BlockBuilder() = default;

ResourceHandle BlockBuilder::import(const StringView name_, ResourceDesc desc_, RestingState resting_, const std::source_location where_) {
	return addResource(String { name_ }, std::move(desc_), Lifetime::eImported, Unwritten::eError, resting_, where_);
}

Version BlockBuilder::previous(const ResourceHandle handle_, const std::source_location where_) {
	::hg::assertrt(handle_.index < _declaration->resources.size());
	const auto& resource = _declaration->resources[handle_.index];
	if (resource.lifetime != Lifetime::eHistory) {
		_declaration->diagnostics.emplace_back(
			diag::Diagnostic::error(
				codes::rg("previous-not-history"),
				std::format("previous() names '{}', which is not a history resource", resource.name)
			)
			.at(locate(where_))
			.label(locate(resource.where), "declared here")
		);
	}

	return Version { handle_, 0u };
}

void BlockBuilder::hostTask(const StringView name_, Vector<ResourceHandle> writes_, const std::source_location where_) {
	_declaration->hostTasks.emplace_back(String { name_ }, std::move(writes_), where_);
}

SlotBuilder BlockBuilder::slot(const SlotId slot_) {
	return SlotBuilder { *_declaration, slot_ };
}
