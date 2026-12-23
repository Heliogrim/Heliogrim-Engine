#include "Bind.hpp"

import Engine.Accel.Lang;
import Engine.Diagnostics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace ir = hg::engine::accel::lang::ir;

namespace {
	ir::BindClass declaredClass(ref<const DeclaredPass> pass_, ref<const ResourceView> view_, ref<const ResourceDesc> desc_);

	bool declares(ref<const DeclaredPass> pass_, ref<const ResourceView> view_);

	Version latestBefore(ref<const Vector<DeclaredPass>> passes_, const u32 pass_, const ResourceHandle handle_);
}

Vector<engine::diag::Diagnostic> hg::engine::render::graph::bind(ref<ExpandedGraph> graph_, ref<InterfaceSource> source_) {
	auto& decl = graph_.declaration;
	const Specialisation specialisation { graph_.features };
	auto diags = Vector<diag::Diagnostic> {};

	for (u32 idx = 0u; idx < decl.passes.size(); ++idx) {
		auto& pass = decl.passes[idx];
		if (pass.effect == nullptr) {
			continue;
		}

		auto interfaces = source_.interfacesOf(pass.effect, specialisation);
		if (not interfaces.has_value()) {
			diags.push_back(std::move(interfaces).error());
			continue;
		}

		auto materials = source_.materialBindingIds(pass.effect);
		materials.append_range(pass.provided);
		const auto passAt = locate(pass.where);
		const auto readsImageSet = std::ranges::any_of(pass.reads, [&](ref<const DeclaredAccess> read_) {
			const auto* set = std::get_if<SetDesc>(&decl.resources[read_.view.handle.index].desc);
			return set != nullptr && set->elements == ResourceKind::eImage && (read_.access & Access::eSampled);
		});
		auto reported = Vector<String> {};

		for (const auto& id : pass.provided) {
			const auto has = [&](ref<const ir::InterfaceDesc> desc_) {
				return std::ranges::contains(desc_.entries, id, &ir::InterfaceEntry::id);
			};
			if (not std::ranges::any_of(*interfaces, has)) {
				diags.push_back(
					diag::Diagnostic::error(
						codes::rg("unknown-provided-bind"),
						std::format("pass '{}' provides '{}', which its effect interface does not have", pass.name, id)
					)
					.at(passAt)
				);
			}
		}

		for (const auto& desc : *interfaces) {
			ir::StageContract stage {};
			auto graphEntries = Vector<ir::InterfaceEntry> {};

			for (const auto& entry : desc.entries) {
				// A bindless id names a slot of the device's set, not a graph resource.
				if (entry.mode == ir::BindMode::eBind && ir::bindlessBinding(entry.id).has_value()) {
					if (not readsImageSet && not std::ranges::contains(reported, entry.id)) {
						reported.push_back(entry.id);
						diags.push_back(
							diag::Diagnostic::error(
								codes::rg("bindless-without-set"),
								std::format(
									"pass '{}' uses the bindless binding '{}' but declares no read of an image resource set",
									pass.name,
									entry.id
								)
							)
							.at(passAt)
						);
					}
					continue;
				}

				// shortcut: per-draw entries have no class of their own yet, a pass lists them with its material ids until one exists
				if (entry.mode != ir::BindMode::eBind || entry.cls == ir::BindClass::ePushConstant || std::ranges::contains(
					materials,
					entry.id
				)) {
					continue;
				}

				graphEntries.push_back(entry);

				Opt<ResourceView> view = None;
				if (const auto renamed = std::ranges::find(pass.binds, entry.id, &DeclaredBind::id); renamed != pass.binds.end()) {
					view = SomeVal<ResourceView>(renamed->view);
				} else if (const auto named = std::ranges::find(decl.resources, entry.id, &DeclaredResource::name); named != decl.resources.
					end()) {
					view = whole(ResourceHandle { static_cast<u32>(named - decl.resources.begin()) });
				}

				if (not view.has_value()) {
					// checkContract reports the unresolved entry.
					continue;
				}

				if (not std::ranges::contains(pass.resolved, entry.id, &ResolvedBind::id)) {
					pass.resolved.push_back(ResolvedBind { entry.id, *view });
				}

				const auto handle = view->handle;
				auto& resource = decl.resources[handle.index];
				stage.provides.push_back(ir::ContractEntry { entry.id, declaredClass(pass, *view, resource.desc), String {}, passAt });
				if (declares(pass, *view)) {
					continue;
				}

				if (entry.access == ir::StorageAccess::eWriteOnly || entry.access == ir::StorageAccess::eReadWrite) {
					// Versions follow pass order, so the write slots in here and every later access moves up one.
					const auto version = latestBefore(decl.passes, idx, handle).n + 1u;
					for (u32 later = idx + 1u; later < decl.passes.size(); ++later) {
						for (auto& write : decl.passes[later].writes) {
							write.version.n += write.version.handle == handle && write.version.n >= version ? 1u : 0u;
						}

						// Renumbered writes carry their reads along; an unpinned read of the version before meant the latest, which is now this write.
						for (auto& read : decl.passes[later].reads) {
							const auto shift = read.version.n >= version || (not read.pinned && read.version.n + 1u == version);
							read.version.n += read.version.handle == handle && shift ? 1u : 0u;
						}
					}

					++resource.versions;
					const auto access = entry.access == ir::StorageAccess::eReadWrite ?
						AccessFlags { Access::eStorageRead } | Access::eStorageWrite :
						AccessFlags { Access::eStorageWrite };
					pass.writes.push_back(DeclaredAccess { *view, Version { handle, version }, access, pass.where });
					continue;
				}

				const auto storage = entry.cls == ir::BindClass::eStorageImage || entry.cls == ir::BindClass::eStorageBuffer;
				const auto access = storage ?
					Access::eStorageRead :
					entry.cls == ir::BindClass::eAccelerationStructure ?
					Access::eAccelRead :
					Access::eSampled;
				pass.reads.push_back(DeclaredAccess { *view, latestBefore(decl.passes, idx, handle), AccessFlags { access }, pass.where });
			}

			diags.append_range(ir::checkContract(graphEntries, stage, materials));
		}
	}

	return diags;
}

/**/

namespace {
	/* The class the pass declaration implies, so a shader that disagrees is a contract mismatch. */
	ir::BindClass declaredClass(ref<const DeclaredPass> pass_, ref<const ResourceView> view_, ref<const ResourceDesc> desc_) {
		const auto storage = AccessFlags { Access::eStorageRead } | Access::eStorageWrite | Access::eAtomic;
		for (const auto& list : { std::cref(pass_.reads), std::cref(pass_.writes) }) {
			for (const auto& access : list.get()) {
				if (not overlaps(access.view, view_)) {
					continue;
				}

				if (access.access & Access::eSampled) {
					return ir::BindClass::eTexture;
				}

				if (access.access & storage) {
					return desc_.is<ImageDesc>() ? ir::BindClass::eStorageImage : ir::BindClass::eStorageBuffer;
				}

				if (access.access & Access::eAccelRead) {
					return ir::BindClass::eAccelerationStructure;
				}
			}
		}

		return ir::BindClass::eNone;
	}

	// A bound view the pass did not declare (another mip, say) still needs its own access and barrier.
	bool declares(ref<const DeclaredPass> pass_, ref<const ResourceView> view_) {
		const auto touches = [&](ref<const DeclaredAccess> access_) { return overlaps(access_.view, view_); };
		return std::ranges::any_of(pass_.reads, touches) || std::ranges::any_of(pass_.writes, touches);
	}

	Version latestBefore(ref<const Vector<DeclaredPass>> passes_, const u32 pass_, const ResourceHandle handle_) {
		auto latest = Version { handle_, 0u };
		for (u32 idx = 0u; idx < pass_; ++idx) {
			for (const auto& write : passes_[idx].writes) {
				if (write.version.handle == handle_ && write.version.n > latest.n) {
					latest = write.version;
				}
			}
		}

		return latest;
	}
}
