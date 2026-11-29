#include "PassBuilder.hpp"

import Engine.Diagnostics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

PassBuilder::PassBuilder(ref<Declaration> declaration_, const PassHandle pass_) noexcept :
	_declaration(std::addressof(declaration_)),
	_pass(pass_) {}

ref<DeclaredPass> PassBuilder::declared() const noexcept {
	return _declaration->passes[_pass.index];
}

void PassBuilder::rejectTransientOutput(ref<const DeclaredAccess> write_) const {
	const auto& pass = declared();
	const auto& resource = _declaration->resources[write_.view.handle.index];
	if (pass.runs == RunPolicy::eOnChange && resource.lifetime != Lifetime::ePersistent && resource.lifetime != Lifetime::eTransient) {
		_declaration->diagnostics.emplace_back(
			diag::Diagnostic::error(
				codes::rg("run-policy-needs-persistent-output"),
				std::format("on-change pass '{}' writes non-persistent resource '{}'", pass.name, resource.name)
			)
			.at(locate(write_.where))
			.note("an on-change pass runs by the identity scope of its persistent outputs")
		);
		return;
	}

	if (pass.runs == RunPolicy::eEveryFrame || resource.lifetime != Lifetime::eTransient) {
		return;
	}

	_declaration->diagnostics.emplace_back(
		diag::Diagnostic::error(
			codes::rg("run-policy-transient-output"),
			std::format("pass '{}' may skip frames but writes transient resource '{}'", pass.name, resource.name)
		)
		.at(locate(write_.where))
		.note("run policies other than every-frame need persistent, history or imported outputs")
	);
}

PassHandle PassBuilder::handle() const noexcept {
	return _pass;
}

ref<PassBuilder> PassBuilder::kind(const PassKind kind_) {
	declared().kind = kind_;
	return *this;
}

ref<PassBuilder> PassBuilder::effect(EffectRef effect_) {
	declared().effect = std::move(effect_);
	return *this;
}

ref<PassBuilder> PassBuilder::reads(const ResourceView view_, const AccessFlags access_, const std::source_location where_) {
	// A pass reads what existed before its own writes, whatever order the calls come in.
	auto& pass = declared();
	const auto own = std::ranges::find(pass.writes, view_.handle, [](const auto& write_) { return write_.view.handle; });
	const auto n = own != pass.writes.end() ? own->version.n - 1u : _declaration->resources[view_.handle.index].versions;
	pass.reads.emplace_back(view_, Version { view_.handle, n }, access_, where_);
	return *this;
}

ref<PassBuilder> PassBuilder::reads(const ResourceHandle handle_, const AccessFlags access_, const std::source_location where_) {
	return reads(whole(handle_), access_, where_);
}

ref<PassBuilder> PassBuilder::reads(const Version version_, const AccessFlags access_, const std::source_location where_) {
	declared().reads.emplace_back(whole(version_.handle), version_, access_, where_, true);
	return *this;
}

Written PassBuilder::writes(const ResourceView view_, const AccessFlags access_, const std::source_location where_) {
	const Version next { view_.handle, ++_declaration->resources[view_.handle.index].versions };
	const auto& write = declared().writes.emplace_back(view_, next, access_, where_);
	rejectTransientOutput(write);
	return Written { next, *this };
}

Written PassBuilder::writes(const ResourceHandle handle_, const AccessFlags access_, const std::source_location where_) {
	return writes(whole(handle_), access_, where_);
}

ref<PassBuilder> PassBuilder::bind(const StringView id_, const ResourceView view_, const std::source_location where_) {
	declared().binds.emplace_back(String { id_ }, view_, where_);
	return *this;
}

ref<PassBuilder> PassBuilder::bind(const StringView id_, const ResourceHandle handle_, const std::source_location where_) {
	return bind(id_, whole(handle_), where_);
}

ref<PassBuilder> PassBuilder::provides(const StringView id_) {
	declared().provided.emplace_back(id_);
	return *this;
}

ref<PassBuilder> PassBuilder::runs(const RunPolicy policy_, const Opt<ResourceHandle> trigger_, const std::source_location where_) {
	auto& pass = declared();
	pass.runs = policy_;
	pass.trigger = trigger_;
	for (const auto& write : pass.writes) {
		rejectTransientOutput(DeclaredAccess { write.view, write.version, write.access, where_ });
	}

	return *this;
}

ref<PassBuilder> PassBuilder::queueHint(const QueueHint hint_) {
	declared().queue = hint_;
	return *this;
}

ref<PassBuilder> PassBuilder::views(const u32 mask_) {
	auto& pass = declared();
	pass.views = mask_;
	pass.maxViews = 0uL;
	return *this;
}

ref<PassBuilder> PassBuilder::views(const ViewRange range_) {
	::hg::assertrt(range_.maxViews > 0);
	auto& pass = declared();
	pass.views = 0uL;
	pass.maxViews = range_.maxViews;
	return *this;
}

ref<PassBuilder> PassBuilder::raster(accel::RasterState state_) {
	declared().raster = std::move(state_);
	return *this;
}

ref<PassBuilder> PassBuilder::in(const SlotId slot_, const std::source_location where_) {
	declared().placements.emplace_back(slot_, Placement::eIn, where_);
	return *this;
}

ref<PassBuilder> PassBuilder::before(const SlotId slot_, const std::source_location where_) {
	declared().placements.emplace_back(slot_, Placement::eBefore, where_);
	return *this;
}

ref<PassBuilder> PassBuilder::after(const SlotId slot_, const std::source_location where_) {
	declared().placements.emplace_back(slot_, Placement::eAfter, where_);
	return *this;
}

PassBuilder Written::pass() const noexcept {
	return owner;
}
