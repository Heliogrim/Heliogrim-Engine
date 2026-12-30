#include "Validate.hpp"

#include "Order.hpp"
#include "Zones.hpp"

import Engine.Diagnostics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	bool unordered(ref<const Declaration> decl_, ref<const Opt<BranchRef>> left_, ref<const Opt<BranchRef>> right_);

	bool within(ref<const Declaration> decl_, ref<const Opt<BranchRef>> scope_, const BranchRef branch_);

	Opt<BranchRef> partialSwitch(
		ref<const Declaration> decl_,
		ref<const DeclaredPass> reader_,
		ref<const DeclaredPass> writer_,
		const ResourceHandle handle_
	);
}

Vector<engine::diag::Diagnostic> hg::engine::render::graph::validate(ref<const ExpandedGraph> graph_) {
	const auto& decl = graph_.declaration;
	auto diags = Vector<diag::Diagnostic> {};

	const auto hostWritten = [&](const ResourceHandle handle_) {
		return std::ranges::any_of(decl.hostTasks, [&](const auto& task_) { return std::ranges::contains(task_.writes, handle_); });
	};

	for (const auto& pass : decl.passes) {
		for (const auto& read : pass.reads) {
			const auto& resource = decl.resources[read.version.handle.index];
			// Persistent and history reads after a partial switch need eKeepLast (D5); imports always hold content.
			if (resource.lifetime == Lifetime::eImported || resource.unwritten != Unwritten::eError || hostWritten(read.version.handle)) {
				continue;
			}

			if (read.version.n != 0u) {
				for (const auto& writer : decl.passes) {
					if (not std::ranges::contains(writer.writes, read.version, &DeclaredAccess::version)) {
						continue;
					}

					const auto partial = partialSwitch(decl, pass, writer, read.version.handle);
					if (not partial.has_value()) {
						continue;
					}

					diags.push_back(
						diag::Diagnostic::error(
							codes::rg("read-without-writer"),
							std::format(
								"pass '{}' reads '{}' after switch '{}', but not every branch writes it",
								pass.name,
								resource.name,
								decl.branchings[partial->branching].name
							)
						).at(locate(read.where)).label(locate(writer.where), "written only in this branch")
						.note(
							resource.lifetime == Lifetime::eTransient ?
							"write it in every branch, or declare an Unwritten policy on the resource" :
							"write it in every branch, or declare Unwritten::eKeepLast to keep last frame's content"
						)
					);
					break;
				}

				continue;
			}

			if (resource.lifetime != Lifetime::eTransient) {
				continue;
			}

			diags.push_back(
				diag::Diagnostic::error(
					codes::rg("read-without-writer"),
					std::format("pass '{}' reads '{}' before any pass writes it", pass.name, resource.name)
				).at(locate(read.where))
				.note("write it in an earlier pass, or declare an Unwritten policy on the resource")
			);
		}
	}

	for (const auto& [sw, at] : forcedInterleaves(graph_)) {
		diags.push_back(
			diag::Diagnostic::error(
				codes::rg("switch-interleave"),
				std::format(
					"pass '{}' both depends on switch '{}' and feeds it, so the switch cannot run as one block",
					decl.passes[at].name,
					decl.branchings[sw].name
				)
			).at(locate(decl.passes[at].where))
			.note("move the pass into the switch, or break one of the dependencies")
		);
	}

	for (const auto& [left, right] : switchCycles(graph_)) {
		diags.push_back(
			diag::Diagnostic::error(
				codes::rg("switch-interleave"),
				std::format(
					"switches '{}' and '{}' each depend on the other, so neither can run as one block",
					decl.branchings[left].name,
					decl.branchings[right].name
				)
			).at(locate(decl.branchings[left].where))
			.note("merge the switches, or break one of the dependencies")
		);
	}

	const auto reach = reachability(graph_);
	for (u32 left = 0u; left < decl.passes.size(); ++left) {
		for (u32 right = left + 1u; right < decl.passes.size(); ++right) {
			// A version one branch reads from the other orders the writers.
			if (not unordered(decl, decl.passes[left].scope, decl.passes[right].scope) || reach[left][right] || reach[right][left]) {
				continue;
			}

			for (const auto& write : decl.passes[right].writes) {
				const auto other = std::ranges::find(
					decl.passes[left].writes,
					write.version.handle,
					[](const auto& a_) { return a_.version.handle; }
				);
				if (other == decl.passes[left].writes.end()) {
					continue;
				}

				diags.push_back(
					diag::Diagnostic::error(
						codes::rg("unordered-writers"),
						std::format(
							"passes '{}' and '{}' write '{}' in branches of one diverge with no order between them",
							decl.passes[left].name,
							decl.passes[right].name,
							decl.resources[write.version.handle.index].name
						)
					).at(locate(write.where)).label(locate(other->where), "also written here")
				);
			}
		}
	}

	for (u32 left = 0u; left < decl.resources.size(); ++left) {
		for (u32 right = left + 1u; right < decl.resources.size(); ++right) {
			const auto& a = decl.resources[left];
			const auto& b = decl.resources[right];
			if (a.name != b.name) {
				continue;
			}

			const auto fits = a.desc.index() == b.desc.index() &&
				(not a.desc.is<ImageDesc>() || compatible(a.desc.as<ImageDesc>(), b.desc.as<ImageDesc>()));
			if (not fits) {
				diags.push_back(
					diag::Diagnostic::error(
						codes::rg("incompatible-description"),
						std::format("resource '{}' is declared twice with incompatible descriptions", a.name)
					).at(locate(b.where)).label(locate(a.where), "first declared here")
				);
			}
		}
	}

	// Versions count in declaration order, which is shape order across blocks: an access placed past the next version's writer cannot be honoured.
	const auto ranks = slotRanks(graph_);
	const auto unplaced = static_cast<u32>(graph_.slots.size()) * 3u;
	const auto against = [&](const u32 early_, const u32 late_) {
		return early_ != late_ && ranks[early_] < unplaced && ranks[late_] < unplaced && ranks[late_] < ranks[early_] &&
			not exclusive(decl, early_, late_);
	};
	for (u32 later = 0u; later < decl.passes.size(); ++later) {
		for (const auto& write : decl.passes[later].writes) {
			if (write.version.n < 2u) {
				continue;
			}

			for (u32 earlier = 0u; earlier < decl.passes.size(); ++earlier) {
				for (const auto& before : decl.passes[earlier].writes) {
					if (before.version.handle == write.version.handle && before.version.n + 1u == write.version.n &&
						against(earlier, later)) {
						diags.push_back(
							diag::Diagnostic::error(
								codes::rg("write-against-slot-order"),
								std::format(
									"pass '{}' writes '{}' version {} but is placed earlier than '{}', which writes the version before",
									decl.passes[later].name,
									decl.resources[write.version.handle.index].name,
									write.version.n,
									decl.passes[earlier].name
								)
							).at(locate(write.where)).label(locate(before.where), "version before written here")
						);
					}
				}
			}
		}
	}

	for (u32 reader = 0u; reader < decl.passes.size(); ++reader) {
		for (const auto& read : decl.passes[reader].reads) {
			// v0 of a history resource is previous(): it reads last frame, whatever the writer's rank
			if (read.version.n < 1u && decl.resources[read.version.handle.index].lifetime == Lifetime::eHistory) {
				continue;
			}

			for (u32 writer = 0u; writer < decl.passes.size(); ++writer) {
				for (const auto& next : decl.passes[writer].writes) {
					if (next.version.handle == read.version.handle && next.version.n == read.version.n + 1u && against(reader, writer)) {
						diags.push_back(
							diag::Diagnostic::error(
								codes::rg("write-against-slot-order"),
								std::format(
									"pass '{}' reads '{}' version {} but is placed after '{}', which writes the next version",
									decl.passes[reader].name,
									decl.resources[read.version.handle.index].name,
									read.version.n,
									decl.passes[writer].name
								)
							).at(locate(read.where)).label(locate(next.where), "next version written here")
						);
					}
				}
			}
		}
	}

	for (u32 idx = 0u; idx < decl.resources.size(); ++idx) {
		const auto& resource = decl.resources[idx];
		const auto cleared = resource.unwritten == Unwritten::eClear ||
			(resource.desc.is<ImageDesc>() && resource.desc.as<ImageDesc>().clear.has_value());
		if (resource.lifetime != Lifetime::eTransient || cleared) {
			continue;
		}

		const auto full = whole(ResourceHandle { idx });
		for (const auto& pass : decl.passes) {
			for (const auto& write : pass.writes) {
				// Loading the old contents, by a storage read or a read of the same resource, initialises nothing.
				const auto loads = static_cast<bool>(write.access & (AccessFlags { Access::eStorageRead } | Access::eAtomic)) ||
					std::ranges::contains(pass.reads, ResourceHandle { idx }, [](const auto& read_) { return read_.view.handle; });
				const auto entire = write.view.mips == full.mips && write.view.layers == full.layers && write.view.aspect == full.aspect;
				if (write.version != Version { ResourceHandle { idx }, 1u } || (entire && not loads)) {
					continue;
				}

				diags.push_back(
					diag::Diagnostic::error(
						codes::rg("partial-first-write"),
						std::format(
							"pass '{}' does not fully initialise '{}' on its first write, the rest stays undefined",
							pass.name,
							resource.name
						)
					).at(locate(write.where))
					.note("write the whole resource first, or declare Unwritten::eClear or a clear value")
				);
			}
		}
	}

	for (const auto& pass : decl.passes) {
		if (pass.runs == RunPolicy::eEveryFrame) {
			continue;
		}

		const auto persistentWrite = std::ranges::any_of(
			pass.writes,
			[&](const auto& write_) {
				return decl.resources[write_.view.handle.index].lifetime == Lifetime::ePersistent;
			}
		);
		const auto readbackWrite = pass.runs == RunPolicy::eWhenReadbackSlotFree &&
			std::ranges::contains(decl.readbacks, static_cast<u32>(std::addressof(pass) - decl.passes.data()), [](const auto& r_) { return r_.pass.index; });
		if (not persistentWrite && not readbackWrite) {
			diags.push_back(
				diag::Diagnostic::error(
					codes::rg("run-policy-needs-persistent-output"),
					std::format("pass '{}' skips frames but writes no persistent resource", pass.name)
				).note("a pass that skips by policy needs a persistent output whose written state it can be skipped by")
			);
		}

		if (pass.runs == RunPolicy::eOnChange &&
			(not pass.trigger.has_value() || decl.resources[pass.trigger->index].lifetime != Lifetime::eImported)) {
			diags.push_back(
				diag::Diagnostic::error(
					codes::rg("on-change-needs-imported-trigger"),
					std::format("on-change pass '{}' has no imported trigger resource", pass.name)
				).note("the trigger's content serial is the identity the pass reruns by")
			);
		}
	}

	for (u32 index = 0; index < decl.resources.size(); ++index) {
		const auto& resource = decl.resources[index];
		if (resource.lifetime == Lifetime::eReadback &&
			not std::ranges::any_of(decl.readbacks, [&](const auto& r_) { return r_.target.index == index; })) {
			diags.push_back(
				diag::Diagnostic::error(
					codes::rg("readback-lifetime-without-readback"),
					std::format("resource '{}' has the readback lifetime but is the target of no readback", resource.name)
				).at(locate(resource.where))
			);
		}
	}

	for (const auto& resource : decl.resources) {
		const auto badScale = resource.desc.is<ImageDesc>() && resource.desc.as<ImageDesc>().extent.mode ==
			ExtentRule::Mode::eTargetRelative &&
			not(resource.desc.as<ImageDesc>().extent.scale > 0.F && std::isfinite(resource.desc.as<ImageDesc>().extent.scale));
		const auto badGrowth = [](ref<const SizeRule> rule_) {
			return rule_.mode == SizeRule::Mode::eSceneCount && not(rule_.growth > 1.F && std::isfinite(rule_.growth));
		};
		const auto growth = (resource.desc.is<BufferDesc>() && badGrowth(resource.desc.as<BufferDesc>().size)) ||
			(resource.desc.is<AccelDesc>() && badGrowth(resource.desc.as<AccelDesc>().maxInstances));
		const auto badTile = [](ref<const SizeRule> rule_) {
			return rule_.mode == SizeRule::Mode::ePerTargetTile && rule_.tile == 0uL;
		};
		const auto tile = (resource.desc.is<BufferDesc>() && badTile(resource.desc.as<BufferDesc>().size)) ||
			(resource.desc.is<AccelDesc>() && badTile(resource.desc.as<AccelDesc>().maxInstances));
		if (tile) {
			diags.push_back(
				diag::Diagnostic::error(
					codes::rg("invalid-resource-size"),
					std::format("resource '{}' declares a tile size of zero", resource.name)
				).at(locate(resource.where))
			);
		}

		if (badScale || growth) {
			diags.push_back(
				diag::Diagnostic::error(
					codes::rg("invalid-resource-size"),
					std::format(
						"resource '{}' declares a {} that is not a finite number{}",
						resource.name,
						badScale ? "scale" : "growth",
						badScale ? " above zero" : " above one"
					)
				).at(locate(resource.where))
			);
		}

		if (not validUnwritten(resource.unwritten, resource.lifetime)) {
			diags.push_back(
				diag::Diagnostic::error(
					codes::rg("invalid-unwritten-policy"),
					std::format("resource '{}' declares an Unwritten policy its lifetime cannot honour", resource.name)
				).at(locate(resource.where))
				.note("eKeepLast needs a persistent or history resource; use eError, eClear or eSkipReaders on a transient")
			);
		}

		if (resource.lifetime != Lifetime::eTransient && not resource.resting.has_value()) {
			diags.push_back(
				diag::Diagnostic::error(
					codes::rg("missing-resting-state"),
					std::format("resource '{}' outlives the frame but declares no resting state", resource.name)
				).at(locate(resource.where))
				.note("declare the layout and access the resource rests in between frames")
			);
		}
	}

	return diags;
}

/**/

namespace {
	bool unordered(ref<const Declaration> decl_, ref<const Opt<BranchRef>> left_, ref<const Opt<BranchRef>> right_) {
		// Switch branches never run together, so only diverge branches race.
		const auto split = splitAt(decl_, left_, right_);
		return split.has_value() && decl_.branchings[*split].diverge;
	}

	bool within(ref<const Declaration> decl_, ref<const Opt<BranchRef>> scope_, const BranchRef branch_) {
		return std::ranges::any_of(
			branchesOf(decl_, scope_),
			[&](const auto& ref_) { return ref_.branching == branch_.branching && ref_.branch == branch_.branch; }
		);
	}

	/* The switch branch the writer sits in, the reader is outside of, and not every sibling branch covers. */
	Opt<BranchRef> partialSwitch(
		ref<const Declaration> decl_,
		ref<const DeclaredPass> reader_,
		ref<const DeclaredPass> writer_,
		const ResourceHandle handle_
	) {
		for (const auto& branch : branchesOf(decl_, writer_.scope)) {
			const auto& branching = decl_.branchings[branch.branching];
			if (branching.diverge || within(decl_, reader_.scope, branch)) {
				continue;
			}

			// A pre-switch version, written in-frame before the switch, passes through the branches that skip the write.
			const auto readerAt = static_cast<u32>(&reader_ - decl_.passes.data());
			const auto writerAt = static_cast<u32>(&writer_ - decl_.passes.data());
			const bool before = std::ranges::any_of(
				std::views::iota(0u, writerAt),
				[&](const u32 idx_) {
					const auto& pass = decl_.passes[idx_];
					const bool inSwitch = std::ranges::any_of(
						branchesOf(decl_, pass.scope),
						[&](const auto& ref_) { return ref_.branching == branch.branching; }
					);
					// A writer inside an earlier switch only counts once that switch writes it in every branch.
					return not inSwitch && not exclusive(decl_, idx_, readerAt) &&
						std::ranges::contains(pass.writes, handle_, [](const auto& write_) { return write_.view.handle; }) &&
						reachesEveryPath(decl_, idx_, readerAt, handle_);
				}
			);
			if (before) {
				return None;
			}

			for (u32 idx = 0u; idx < branching.branches; ++idx) {
				const auto covers = std::ranges::any_of(
					decl_.passes,
					[&](const auto& pass_) {
						return within(decl_, pass_.scope, BranchRef { branch.branching, idx }) &&
							std::ranges::contains(pass_.writes, handle_, [](const auto& write_) { return write_.view.handle; });
					}
				);
				if (not covers) {
					return branch;
				}
			}
		}

		return None;
	}
}
