#include "GroupBuilder.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

GroupBuilder::GroupBuilder(
	ref<Declaration> declaration_,
	String suffix_,
	Opt<BranchRef> scope_,
	const u32 iteration_,
	ptr<Vector<PingPongPair>> pingPongs_,
	Opt<String> tableSuffix_
) :
	_declaration(std::addressof(declaration_)),
	_suffix(std::move(suffix_)),
	_scope(scope_),
	_iteration(iteration_),
	_ownPingPongs(),
	_pingPongs(pingPongs_ != nullptr ? pingPongs_ : std::addressof(_ownPingPongs)),
	_tableSuffix(pingPongs_ != nullptr && tableSuffix_.has_value() ? std::move(*tableSuffix_) : _suffix) {}

GroupBuilder::~GroupBuilder() = default;

ResourceHandle GroupBuilder::addResource(
	String name_,
	ResourceDesc desc_,
	const Lifetime lifetime_,
	const Unwritten unwritten_,
	Opt<RestingState> resting_,
	std::source_location where_
) {
	const ResourceHandle handle { static_cast<u32>(_declaration->resources.size()) };
	_declaration->resources.emplace_back(
		std::move(name_),
		std::move(desc_),
		lifetime_,
		unwritten_,
		resting_,
		_scope,
		0u,
		where_
	);
	return handle;
}

PassBuilder GroupBuilder::addPass(const StringView name_, BodyFactory body_, const std::source_location where_) {
	const PassHandle handle { static_cast<u32>(_declaration->passes.size()) };
	_declaration->passes.push_back(
		DeclaredPass {
			.name = std::format("{}{}", name_, _suffix),
			.body = std::move(body_),
			.kind = PassKind::eGraphics,
			.effect = {},
			.reads = {},
			.writes = {},
			.binds = {},
			.runs = RunPolicy::eEveryFrame,
			.trigger = None,
			.queue = QueueHint::eGraphics,
			.placements = {},
			.scope = _scope,
			.where = where_
		}
	);
	return PassBuilder { *_declaration, handle };
}

ResourceHandle GroupBuilder::resource(
	const StringView name_,
	ResourceDesc desc_,
	const Lifetime lifetime_,
	const Unwritten unwritten_,
	Opt<RestingState> resting_,
	std::source_location where_
) {
	return addResource(std::format("{}{}", name_, _suffix), std::move(desc_), lifetime_, unwritten_, resting_, where_);
}

PingPong GroupBuilder::pingPong(const StringView name_, ResourceDesc desc_, const std::source_location where_) {
	auto found = std::ranges::find(*_pingPongs, name_, &PingPongPair::name);
	if (found == _pingPongs->end()) {
		// The pair carries the suffix of the group owning the table, and never reuses a name of another pair.
		auto base = std::format("{}{}", name_, _tableSuffix);
		for (u32 n = 1u; std::ranges::contains(_declaration->resources, std::format("{}#a", base), &DeclaredResource::name); ++n) {
			base = std::format("{}{}~{}", name_, _tableSuffix, n);
		}
		const auto a = addResource(std::format("{}#a", base), desc_, Lifetime::eTransient, Unwritten::eError, None, where_);
		const auto b = addResource(std::format("{}#b", base), desc_, Lifetime::eTransient, Unwritten::eError, None, where_);
		found = _pingPongs->insert(_pingPongs->end(), PingPongPair { String { name_ }, { a, b } });
	}

	return PingPong { .read = found->handles[(_iteration + 1u) % 2u], .write = found->handles[_iteration % 2u] };
}

void GroupBuilder::repeat(const u32 count_, FnRef<void(ref<GroupBuilder>, u32)> declare_) {
	Vector<PingPongPair> pingPongs {};
	for (u32 i = 0; i < count_; ++i) {
		GroupBuilder group { *_declaration, std::format("{}#{}", _suffix, i), _scope, i, std::addressof(pingPongs), SomeVal<String>(_suffix) };
		declare_(group, i);
	}
}

BranchBuilder GroupBuilder::branching(const StringView name_, const bool diverge_, const u32 branches_, const std::source_location where_) {
	const auto index = static_cast<u32>(_declaration->branchings.size());
	_declaration->branchings.emplace_back(std::format("{}{}", name_, _suffix), diverge_, branches_, _scope, where_);
	return BranchBuilder { *_declaration, index, _suffix, _iteration, _pingPongs, _tableSuffix };
}

SwitchBuilder GroupBuilder::switch_(const StringView name_, const u32 branches_, const std::source_location where_) {
	return branching(name_, false, branches_, where_);
}

DivergeBuilder GroupBuilder::diverge(const StringView name_, const u32 branches_, const std::source_location where_) {
	return branching(name_, true, branches_, where_);
}

BranchBuilder::BranchBuilder(
	ref<Declaration> declaration_,
	const u32 branching_,
	String suffix_,
	const u32 iteration_,
	ptr<Vector<GroupBuilder::PingPongPair>> pingPongs_,
	String tableSuffix_
) noexcept :
	_declaration(std::addressof(declaration_)),
	_branching(branching_),
	_suffix(std::move(suffix_)),
	_iteration(iteration_),
	_pingPongs(pingPongs_),
	_tableSuffix(std::move(tableSuffix_)) {}

ref<BranchBuilder> BranchBuilder::branch(const u32 index_, FnRef<void(ref<GroupBuilder>)> declare_) {
	GroupBuilder group { *_declaration, _suffix, BranchRef { _branching, index_ }, _iteration, _pingPongs, _tableSuffix };
	declare_(group);
	return *this;
}
