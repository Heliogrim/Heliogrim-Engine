#include "Validate.hpp"

import Engine.Diagnostics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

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
	Opt<BranchRef> partialSwitch(ref<const Declaration> decl_, ref<const DeclaredPass> reader_, ref<const DeclaredPass> writer_, const ResourceHandle handle_) {
		for (const auto& branch : branchesOf(decl_, writer_.scope)) {
			const auto& branching = decl_.branchings[branch.branching];
			if (branching.diverge || within(decl_, reader_.scope, branch)) {
				continue;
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

Vector<engine::diag::Diagnostic> hg::engine::render::graph::validate(ref<const ExpandedGraph> graph_) {
	const auto& decl = graph_.declaration;
	Vector<diag::Diagnostic> diags {};

	const auto hostWritten = [&](const ResourceHandle handle_) {
		return std::ranges::any_of(decl.hostTasks, [&](const auto& task_) { return std::ranges::contains(task_.writes, handle_); });
	};

	for (const auto& pass : decl.passes) {
		for (const auto& read : pass.reads) {
			const auto& resource = decl.resources[read.version.handle.index];
			if (resource.lifetime != Lifetime::eTransient || resource.unwritten != Unwritten::eError || hostWritten(read.version.handle)) {
				continue;
			}
			if (read.version.n != 0u) {
				const auto writer = std::ranges::find_if(
					decl.passes,
					[&](const auto& pass_) { return std::ranges::contains(pass_.writes, read.version, &DeclaredAccess::version); }
				);
				const auto partial = writer != decl.passes.end() ? partialSwitch(decl, pass, *writer, read.version.handle) : Opt<BranchRef> {};
				if (partial.has_value()) {
					diags.push_back(
						diag::Diagnostic::error(
							codes::rg("read-without-writer"),
							std::format(
								"pass '{}' reads '{}' after switch '{}', but not every branch writes it",
								pass.name,
								resource.name,
								decl.branchings[partial->branching].name
							)
						).at(locate(read.where)).label(locate(writer->where), "written only in this branch")
						.note("write it in every branch, or declare an Unwritten policy on the resource")
					);
				}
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

	for (u32 left = 0u; left < decl.passes.size(); ++left) {
		for (u32 right = left + 1u; right < decl.passes.size(); ++right) {
			if (not unordered(decl, decl.passes[left].scope, decl.passes[right].scope)) {
				continue;
			}
			for (const auto& write : decl.passes[right].writes) {
				const auto other = std::ranges::find(decl.passes[left].writes, write.version.handle, [](const auto& a_) { return a_.version.handle; });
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

	for (const auto& resource : decl.resources) {
		const auto badScale = resource.desc.is<ImageDesc>() && resource.desc.as<ImageDesc>().extent.mode == ExtentRule::Mode::eTargetRelative &&
			not (resource.desc.as<ImageDesc>().extent.scale > 0.F && std::isfinite(resource.desc.as<ImageDesc>().extent.scale));
		const auto badGrowth = [](ref<const SizeRule> rule_) {
			return rule_.mode == SizeRule::Mode::eSceneCount && not(rule_.growth > 1.F && std::isfinite(rule_.growth));
		};
		const auto growth = (resource.desc.is<BufferDesc>() && badGrowth(resource.desc.as<BufferDesc>().size)) ||
			(resource.desc.is<AccelDesc>() && badGrowth(resource.desc.as<AccelDesc>().maxInstances));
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
