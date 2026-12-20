#include "GroupBuilder.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	/** Empty when the declarations are one resource, else the differing field; "description" means incompatible. */
	StringView differs(
		ref<const DeclaredResource> first_,
		ref<const ResourceDesc> desc_,
		const Lifetime lifetime_,
		const Unwritten unwritten_,
		ref<const Opt<RestingState>> resting_
	) {
		const auto& desc = first_.desc;
		if (desc.index() != desc_.index()) {
			return "description";
		}

		if (desc.is<ImageDesc>()) {
			const auto& left = desc.as<ImageDesc>();
			const auto& right = desc_.as<ImageDesc>();
			if (not compatible(left, right)) {
				return "description";
			}

			// shortcut: clear values compare by presence only, the shared desc owns the exact value.
			if (left.cube != right.cube || left.clear.has_value() != right.clear.has_value()) {
				return "cube or clear presence";
			}

		} else if (desc.is<BufferDesc>()) {
			if (not(desc.as<BufferDesc>() == desc_.as<BufferDesc>())) {
				return "description";
			}

		} else if (desc.is<AccelDesc>()) {
			if (not(desc.as<AccelDesc>() == desc_.as<AccelDesc>())) {
				return "description";
			}

		} else if (not(desc.as<SetDesc>() == desc_.as<SetDesc>())) {
			return "description";
		}

		if (first_.lifetime != lifetime_) {
			return "lifetime";
		}

		if (first_.unwritten != unwritten_) {
			return "Unwritten policy";
		}

		if (first_.resting.has_value() != resting_.has_value()) {
			return "resting state";
		}

		if (resting_.has_value() && (first_.resting->layout != resting_->layout || first_.resting->access.unwrap != resting_->access.
			unwrap)) {
			return "resting state";
		}

		return {};
	}
}

GroupBuilder::GroupBuilder(
	ref<Declaration> declaration_,
	String suffix_,
	const Opt<BranchRef> scope_,
	const u32 iteration_,
	const ptr<Vector<PingPongPair>> pingPongs_,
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
	const Opt<RestingState> resting_,
	const std::source_location where_
) {
	// One name is one logical resource across blocks; a refused merge keeps both and reports the pair.
	const auto found = std::ranges::find(_declaration->resources, name_, &DeclaredResource::name);
	if (found != _declaration->resources.end()) {
		const auto& first = *found;
		const auto difference = differs(first, desc_, lifetime_, unwritten_, resting_);
		if (difference.empty()) {
			return ResourceHandle { static_cast<u32>(found - _declaration->resources.begin()) };
		}

		const auto incompatible = difference == "description";
		_declaration->diagnostics.push_back(
			diag::Diagnostic::error(
				incompatible ? codes::rg("incompatible-description") : codes::rg("conflicting-redeclaration"),
				incompatible ?
				std::format("resource '{}' is declared twice with incompatible descriptions", name_) :
				std::format("resource '{}' is declared twice and the declarations differ in {}", name_, difference)
			).at(locate(where_)).label(locate(first.where), "first declared here")
		);
	}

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
	const Opt<RestingState> resting_,
	const std::source_location where_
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

ReadbackHandle GroupBuilder::readback(const ResourceView source_, const std::source_location where_) {
	const auto existing = std::ranges::find(_declaration->readbacks, source_.handle, [](const auto& r_) { return r_.source.handle; });
	if (existing != _declaration->readbacks.end()) {
		const auto& first = *existing;
		const auto& firstScope = _declaration->passes[first.pass.index].scope;
		const auto sameScope = firstScope.has_value() == _scope.has_value() &&
			(not _scope.has_value() || (firstScope->branching == _scope->branching && firstScope->branch == _scope->branch));
		const auto sameView = first.source.mips == source_.mips && first.source.layers == source_.layers &&
			first.source.aspect == source_.aspect;
		if (not sameScope || not sameView) {
			_declaration->diagnostics.push_back(
				diag::Diagnostic::error(
					codes::rg("conflicting-readback"),
					std::format("a second readback of '{}' differs in {} from the first", first.name, sameScope ? "view" : "branch scope")
				).at(locate(where_)).label(locate(first.where), "first declared here")
			);
		}
		return ReadbackHandle { static_cast<u32>(existing - _declaration->readbacks.begin()) };
	}

	// Copied: addResource may reallocate the resources.
	const auto source = _declaration->resources[source_.handle.index];
	if (not source.desc.is<ImageDesc>() && not source.desc.is<BufferDesc>()) {
		_declaration->diagnostics.push_back(
			diag::Diagnostic::error(
				codes::rg("readback-unsupported-resource"),
				std::format("readback of '{}', which is neither an image nor a buffer", source.name)
			).at(locate(where_))
		);
		return ReadbackHandle { ~u32 { 0 } };
	}

	const auto name = std::format("{}::readback", source.name);
	// shortcut: an image source sizes the target 0, the executor derives the byte count at adoption.
	const auto size = source.desc.is<BufferDesc>() ?
		source.desc.as<BufferDesc>().size :
		SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = 0, .stride = 0, .countName = "", .capacity = 0, .growth = 1.F };
	const auto target = addResource(
		name,
		BufferDesc { .size = size },
		Lifetime::eReadback,
		Unwritten::eError,
		RestingState { vk::ImageLayout::eUndefined, Access::eHostRead },
		where_
	);

	const auto handle = addPass(name, BodyFactory {}, where_)
		.kind(PassKind::eTransfer)
		.runs(RunPolicy::eWhenReadbackSlotFree)
		.reads(source_, Access::eTransferSrc, where_)
		.writes(target, Access::eTransferDst, where_)
		.pass()
		.handle();
	// The source name already carries the suffix.
	_declaration->passes[handle.index].name = name;

	_declaration->readbacks.push_back(DeclaredReadback { source.name, source_, target, handle, where_ });
	return ReadbackHandle { static_cast<u32>(_declaration->readbacks.size() - 1uz) };
}

ReadbackHandle GroupBuilder::readback(const ResourceHandle source_, const std::source_location where_) {
	return readback(whole(source_), where_);
}

void GroupBuilder::repeat(const u32 count_, FnRef<void(ref<GroupBuilder>, u32)> declare_) {
	auto pingPongs = Vector<PingPongPair> {};
	for (u32 i = 0; i < count_; ++i) {
		GroupBuilder group {
			*_declaration, std::format("{}#{}", _suffix, i), _scope, i, std::addressof(pingPongs), SomeVal<String>(_suffix)
		};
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
	const ptr<Vector<GroupBuilder::PingPongPair>> pingPongs_,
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
