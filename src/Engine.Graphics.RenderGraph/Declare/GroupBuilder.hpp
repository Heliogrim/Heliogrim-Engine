#pragma once

#include "Declaration.hpp"
#include "PassBuilder.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/** The two handles a ping-pong resource alternates between in one iteration. */
	struct PingPong {
		ResourceHandle read;
		ResourceHandle write;
	};

	class BranchBuilder;
	using SwitchBuilder = BranchBuilder;
	using DivergeBuilder = BranchBuilder;

	/**
	 * Scope that declares passes and resources: a repeat iteration, a branch, or (as base of `BlockBuilder`) the block.
	 */
	class GroupBuilder {
	public:
		using this_type = GroupBuilder;

		struct PingPongPair {
			String name;
			std::array<ResourceHandle, 2> handles;
		};

	public:
		/**
		 * `suffix_` is appended to pass and resource names (`#i` in a repeat); `pingPongs_` is shared by all iterations
		 * of one repeat (named after `tableSuffix_`, the suffix of its owner), a null pointer gives the scope its own.
		 */
		GroupBuilder(
			ref<Declaration> declaration_,
			String suffix_ = {},
			const Opt<BranchRef> scope_ = None,
			const u32 iteration_ = 0,
			const ptr<Vector<PingPongPair>> pingPongs_ = nullptr,
			Opt<String> tableSuffix_ = None
		);

		GroupBuilder(const GroupBuilder&) = delete;

		GroupBuilder(GroupBuilder&&) = delete;

		~GroupBuilder();

	public:
		ref<this_type> operator=(const GroupBuilder&) = delete;

		ref<this_type> operator=(GroupBuilder&&) = delete;

	protected:
		ptr<Declaration> _declaration;
		String _suffix;
		Opt<BranchRef> _scope;
		u32 _iteration;
		Vector<PingPongPair> _ownPingPongs;
		ptr<Vector<PingPongPair>> _pingPongs;
		String _tableSuffix;

	protected:
		[[nodiscard]] ResourceHandle addResource(
			String name_,
			ResourceDesc desc_,
			const Lifetime lifetime_,
			const Unwritten unwritten_,
			const Opt<RestingState> resting_,
			const std::source_location where_
		);

		[[nodiscard]] PassBuilder addPass(const StringView name_, BodyFactory body_, const std::source_location where_);

	public:
		/** A name already declared with the same description returns the existing handle, across blocks too. */
		[[nodiscard]] ResourceHandle resource(
			const StringView name_,
			ResourceDesc desc_,
			const Lifetime lifetime_,
			const Unwritten unwritten_ = Unwritten::eError,
			const Opt<RestingState> resting_ = None,
			const std::source_location where_ = std::source_location::current()
		);

		/**
		 * A transient resource that alternates between two handles across repeat iterations: iteration `i` writes
		 * what iteration `i + 1` reads.
		 */
		[[nodiscard]] PingPong pingPong(
			const StringView name_,
			ResourceDesc desc_,
			const std::source_location where_ = std::source_location::current()
		);

		/** Whether a pass of this name is declared, for a helper shared by blocks that must declare its pass once. */
		[[nodiscard]] bool hasPass(const StringView name_) const noexcept {
			return std::ranges::any_of(_declaration->passes, [&](const auto& pass_) { return pass_.name == name_; });
		}

		/** A pass whose bodies come from `body_`, for bodies that carry per-declaration state. */
		[[nodiscard]] PassBuilder pass(
			const StringView name_,
			BodyFactory body_,
			const std::source_location where_ = std::source_location::current()
		) {
			return addPass(name_, std::move(body_), where_);
		}

		template <class Body_>
		[[nodiscard]] PassBuilder pass(const StringView name_, const std::source_location where_ = std::source_location::current()) {
			return addPass(name_, BodyFactory { [] { return makeBody<Body_>(); } }, where_);
		}

		/** One source has one target: a second call returns the first handle. Accel and set sources record RG0023 and return an invalid handle (`~0u`); a repeat with another view or branch scope records RG0025. */
		[[nodiscard]] ReadbackHandle readback(
			const ResourceView source_,
			const std::source_location where_ = std::source_location::current()
		);

		[[nodiscard]] ReadbackHandle readback(
			const ResourceHandle source_,
			const std::source_location where_ = std::source_location::current()
		);

		/** Unrolls now: iteration `i` suffixes its names with `#i`. */
		void repeat(const u32 count_, FnRef<void(ref<GroupBuilder>, u32)> declare_);

		/** Records the switch with this scope as parent; nest switches to express combinations. */
		[[nodiscard]] SwitchBuilder switch_(
			const StringView name_,
			const u32 branches_,
			const std::source_location where_ = std::source_location::current()
		);

		[[nodiscard]] DivergeBuilder diverge(
			const StringView name_,
			const u32 branches_,
			const std::source_location where_ = std::source_location::current()
		);

	private:
		[[nodiscard]] BranchBuilder branching(
			const StringView name_,
			const bool diverge_,
			const u32 branches_,
			const std::source_location where_
		);
	};

	/**
	 * Records the branches of one switch (exactly one runs) or diverge (all run, unordered).
	 */
	class BranchBuilder {
	public:
		using this_type = BranchBuilder;

	public:
		BranchBuilder(
			ref<Declaration> declaration_,
			const u32 branching_,
			String suffix_,
			const u32 iteration_,
			const ptr<Vector<GroupBuilder::PingPongPair>> pingPongs_,
			String tableSuffix_
		) noexcept;

		// Points into the parent scope's ping-pong table, so it must not outlive (or leave) the statement that made it
		BranchBuilder(const BranchBuilder&) = delete;

		BranchBuilder(BranchBuilder&&) = delete;

	public:
		ref<this_type> operator=(const BranchBuilder&) = delete;

		ref<this_type> operator=(BranchBuilder&&) = delete;

	private:
		ptr<Declaration> _declaration;
		u32 _branching;
		String _suffix;
		u32 _iteration;
		ptr<Vector<GroupBuilder::PingPongPair>> _pingPongs;
		String _tableSuffix;

	public:
		ref<this_type> branch(const u32 index_, FnRef<void(ref<GroupBuilder>)> declare_);
	};
}
