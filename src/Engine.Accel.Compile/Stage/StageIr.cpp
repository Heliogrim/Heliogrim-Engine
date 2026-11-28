#include "StageIr.hpp"

#include "../Pass/VkVertexFormat.hpp"
#include "../Profile/EffectProfile.hpp"
#include "../Spec/EffectSpecification.hpp"

import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics;
import Engine.Logging;

using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel::lang;
using namespace hg::engine::accel;
using namespace hg;

ModuleTargetStage hg::engine::accel::toModuleTargetStage(const EntryKind entry_) noexcept {
	switch (entry_) {
		case EntryKind::eVertex: return ModuleTargetStage::eVertex;
		case EntryKind::eTessCtrl: return ModuleTargetStage::eTessCtrl;
		case EntryKind::eTessEval: return ModuleTargetStage::eTessEval;
		case EntryKind::eGeometry: return ModuleTargetStage::eGeometry;
		case EntryKind::eFragment: return ModuleTargetStage::eFragment;
		case EntryKind::eCompute: return ModuleTargetStage::eCompute;
	}
	return ModuleTargetStage::eUndefined;
}

namespace {
	[[nodiscard]] Diagnostics fail(ref<const DiagnosticCodeInfo> code_, String message_) {
		return Diagnostics { Diagnostic::error(code_, std::move(message_)).at(NoLocation {}) };
	}

	[[nodiscard]] bool hasError(ref<const Diagnostics> diagnostics_) {
		return std::ranges::any_of(
			diagnostics_,
			[](ref<const Diagnostic> d_) { return d_.severity() == Severity::eError; }
		);
	}

	/* inbound variables carrying a SymbolId and a VkBindLocation: (id, vertex offset, vertex format or -1), sorted */
	[[nodiscard]] Vector<std::tuple<String, u32, s32>> vertexOffsetsOf(ref<const Intermediate> stage_) {
		Vector<std::tuple<String, u32, s32>> offsets {};
		for (const auto& var : stage_.rep.globalScope.inbound) {

			const SymbolIdAnnotation* id = nullptr;
			const VkBindLocationAnnotation* location = nullptr;
			for (auto* cur = var->annotation.get(); cur != nullptr; cur = cur->next.get()) {
				if (cur->type == AnnotationType::eSymbolId) {
					id = static_cast<const SymbolIdAnnotation*>(cur);
				} else if (cur->type == AnnotationType::eVkBindLocation) {
					location = static_cast<const VkBindLocationAnnotation*>(cur);
				}
			}

			if (id != nullptr && location != nullptr && location->vkOffset >= 0) {
				offsets.emplace_back(String { id->symbolId }, static_cast<u32>(location->vkOffset), location->vkFormat);
			}
		}

		std::ranges::sort(offsets);
		return offsets;
	}

	/* the class decides, not the direction: written storage buffers and images are outputs */
	[[nodiscard]] Opt<BindType> bindTypeOf(std::span<const InterfaceEntry> entries_, ref<const String> id_) {
		for (const auto& entry : entries_) {
			if (entry.mode != BindMode::eForward && entry.id == id_) {
				return bindTypeOfClass(entry.cls);
			}
		}
		return None;
	}
}

namespace {
	struct StageInputs {
		Vector<const Module*> modules;
		Vector<String> outputs;
		bool skippedText;
		VariantKey key;
	};

	/* the input modules and the variant key of one stage; resolves nothing */
	[[nodiscard]] StageInputs stageInputs(
		ref<const Intermediate> stage_,
		ref<const EffectProfile> profile_,
		ref<const EffectSpecification> spec_,
		ref<const StageFlagBits> flags_,
		const bool exportStage_
	) {
		Vector<const Module*> modules {};
		modules.reserve(profile_._modules.size() + 1uLL);
		bool skippedText = false;
		for (const auto& mod : profile_._modules) {
			if (mod.ir != nullptr) {
				modules.emplace_back(mod.ir.get());
			} else if (not mod.lang.text.empty()) {
				skippedText = true;
			}
		}
		modules.emplace_back(stage_.ir.get());

		Vector<String> outputs {};
		if (exportStage_) {
			for (const auto& symbol : spec_.targetSymbols()) {
				outputs.emplace_back(symbol->symbolName);
			}
		}

		const auto offsets = vertexOffsetsOf(stage_);

		/* Key: the input modules, not the merged one, so a hit merges nothing. */
		auto key = makeVariantKey(*stage_.ir, profile_._toggles, outputs); {
			ContentHasher h {};
			h.put(static_cast<u64>(modules.size()));
			for (const auto* mod : modules) {
				h.put(contentHash(*mod));
			}
			h.put(flags_);
			h.put(static_cast<u64>(offsets.size()));
			for (const auto& [id, offset, format] : offsets) {
				h.put(StringView { id });
				h.put(offset);
				h.put(format);
			}

			/* the pass contract as checked for this stage; `at` stays out of the key */
			const auto putEntries = [&h](ref<const Vector<ContractEntry>> entries_) {
				h.put(static_cast<u64>(entries_.size()));
				for (const auto& entry : entries_) {
					h.put(StringView { entry.id });
					h.put(entry.cls);
					h.put(StringView { entry.typeName });
				}
			};
			const auto* const contract = spec_.stageContract();
			h.put(contract != nullptr);
			if (contract != nullptr) {
				putEntries(contract->provides);
				putEntries(exportStage_ ? contract->requires_ : Vector<ContractEntry> {});
			}
			key.mod = h.value;
		}
		return StageInputs { std::move(modules), std::move(outputs), skippedText, key };
	}
}

std::expected<smr<const hg::engine::accel::lang::ir::Resolved>, Diagnostics> hg::engine::accel::resolveStageIr(
	ref<const Intermediate> stage_,
	ref<const EffectProfile> profile_,
	ref<const EffectSpecification> spec_,
	ref<const StageFlagBits> flags_,
	ref<VariantCache> cache_,
	const bool exportStage_
) {

	if (stage_.ir == nullptr) {
		return std::unexpected(fail(codes::asl("internal-inconsistent-pipeline"), "stage has no shader code"));
	}

	auto [modules, outputs, skippedText, key] = stageInputs(stage_, profile_, spec_, flags_, exportStage_);

	Diagnostics failure {};
	auto resolved = cache_.getOrCreate(
		key,
		[&]() -> smr<const hg::engine::accel::lang::ir::Resolved> {

			/* non-fatal parser/typecheck diagnostics; merge drops them, so log them from the inputs */
			engine::diag::LogSink sink {};
			for (const auto* mod : modules) {
				for (const auto& warning : mod->warnings) {
					Diagnostic logged { warning };
					logged.addNote("while checking module '" + mod->name + "'");
					sink.emit(std::move(logged));
				}
			}

			if (skippedText) {
				Logger::warn("Ir stage skips profile '{}' modules without ir; their text is not emitted", profile_._name);
			}

			auto merged = merge(modules);
			if (not merged.has_value()) {
				failure = std::move(merged).error();
				return {};
			}

			failure = checkStageValidity(*merged, stage_.ir->entry);
			if (hasError(failure)) {
				return {};
			}
			failure.clear();

			auto fixed = fixToggles(*merged, ToggleSources { .pass = {}, .profile = profile_._toggles, .material = {} });
			if (not fixed.has_value()) {
				failure = std::move(fixed).error();
				return {};
			}

			auto flat = resolveToggles(*merged, fixed->toggles);
			if (not flat.has_value()) {
				failure = std::move(flat).error();
				return {};
			}

			/* unknown target symbols are errors, the slice would silently keep nothing */
			const auto all = computeInterface(*flat);
			for (const auto& id : outputs) {
				if (std::ranges::none_of(all, [&](ref<const InterfaceEntry> e_) { return not e_.input && e_.id == id; })) {
					failure = fail(codes::asl("missing-stage-output"), "target symbol '" + id + "' is not an output of the stage");
					return {};
				}
			}

			const auto* const declared = spec_.stageContract();

			/* required outputs survive the target slice; an empty target list already keeps every output */
			auto kept = outputs;
			if (exportStage_ && declared != nullptr && not kept.empty()) {
				for (const auto& req : declared->requires_) {
					if (not std::ranges::contains(kept, req.id)) {
						kept.emplace_back(req.id);
					}
				}
			}

			auto sliced = slice(*flat, kept);
			auto interfaceEntries = computeInterface(sliced);

			/* the pass provides to every stage and requires of the export stage; bindings it does not name provide themselves */
			StageContract contract {};
			if (declared != nullptr) {
				contract.provides = declared->provides;
				if (exportStage_) {
					contract.requires_ = declared->requires_;
				}
			}
			// shortcut: unnamed bindings are self-provided until material bindings are wired; check them against materials then
			for (const auto& entry : interfaceEntries) {
				if (
					entry.input && entry.mode == BindMode::eBind &&
					std::ranges::find(contract.provides, entry.id, &ContractEntry::id) == contract.provides.end()
				) {
					contract.provides.emplace_back(ContractEntry { .id = entry.id });
				}
			}

			failure = checkContract(interfaceEntries, contract, {});
			if (hasError(failure)) {
				return {};
			}
			for (auto& warning : failure) {
				warning.addNote("while checking the stage contract");
				sink.emit(std::move(warning));
			}
			failure.clear();

			return make_smr<const hg::engine::accel::lang::ir::Resolved>(new hg::engine::accel::lang::ir::Resolved { std::move(sliced), std::move(interfaceEntries), key });
		}
	);

	if (resolved == nullptr) {
		return std::unexpected(std::move(failure));
	}
	return resolved;
}

std::expected<PipelineKey, Diagnostics> hg::engine::accel::pipelineKeyOf(
	const std::span<const Intermediate* const> stages_,
	const std::span<const StageFlagBits> flags_,
	ref<const EffectProfile> profile_,
	ref<const EffectSpecification> spec_,
	const bool exportLast_,
	std::span<const u8> follows_,
	const Tier tier_
) {

	if (stages_.empty()) {
		return std::unexpected(fail(codes::asl("internal-inconsistent-pipeline"), "pipeline has no stages"));
	}
	if (stages_.size() != flags_.size()) {
		return std::unexpected(fail(codes::asl("internal-inconsistent-pipeline"), "stage and flag counts differ"));
	}

	PipelineKey key { .tier = tier_ };
	key.stages.reserve(stages_.size());
	for (size_t idx = 0uLL; idx < stages_.size(); ++idx) {
		if (stages_[idx] == nullptr || stages_[idx]->ir == nullptr) {
			return std::unexpected(fail(codes::asl("internal-inconsistent-pipeline"), "stage has no shader code"));
		}
		/* target symbols are the effect's exports: only the effect's last stage is sliced to them */
		key.stages.emplace_back(
			stageInputs(*stages_[idx], profile_, spec_, flags_[idx], exportLast_ && idx + 1uLL == stages_.size()).key
		);
	}

	/* the layout depends on follows_ (shortcut: 64 stages, never reached) */
	for (size_t idx = 0uLL; idx < stages_.size() && idx < 64uLL; ++idx) {
		key.follows |= (idx < follows_.size() && follows_[idx] == 0u) ? 0uLL : (1uLL << idx);
	}

	return key;
}

std::expected<Vector<smr<StageDerivat>>, Diagnostics> hg::engine::accel::composePipelineIr(
	std::span<const Intermediate* const> stages_,
	std::span<const StageFlagBits> flags_,
	ref<const EffectProfile> profile_,
	ref<const EffectSpecification> spec_,
	ref<VariantCache> cache_,
	ref<PipelineLayoutCache> layouts_,
	smr<const ResolvedPipeline>* pipeline_,
	const bool exportLast_,
	std::span<const u8> follows_,
	const Tier tier_
) {

	if (stages_.empty()) {
		return std::unexpected(fail(codes::asl("internal-inconsistent-pipeline"), "pipeline has no stages"));
	}
	if (stages_.size() != flags_.size()) {
		return std::unexpected(fail(codes::asl("internal-inconsistent-pipeline"), "stage and flag counts differ"));
	}

	/* a pipeline hit needs only the stage keys: nothing is resolved or checked outside the build path */
	auto keyed = pipelineKeyOf(stages_, flags_, profile_, spec_, exportLast_, follows_, tier_);
	if (not keyed.has_value()) {
		return std::unexpected(std::move(keyed).error());
	}
	const auto key = std::move(keyed).value();

	Diagnostics failure {};
	auto pipeline = layouts_.getOrCreate(
		key,
		[&]() -> smr<const ResolvedPipeline> {
			Vector<smr<const hg::engine::accel::lang::ir::Resolved>> resolved {};
			resolved.reserve(stages_.size());
			for (size_t idx = 0uLL; idx < stages_.size(); ++idx) {
				auto stage = resolveStageIr(
					*stages_[idx],
					profile_,
					spec_,
					flags_[idx],
					cache_,
					exportLast_ && idx + 1uLL == stages_.size()
				);
				if (not stage.has_value()) {
					failure = std::move(stage).error();
					return {};
				}
				resolved.emplace_back(std::move(stage).value());
			}

			/* checked per run of directly adjacent stages; a legacy text stage between two ir stages breaks the run */
			{
				Vector<std::pair<EntryKind, Vector<InterfaceEntry>>> chain {};
				for (size_t idx = 0uLL; idx <= resolved.size(); ++idx) {
					if (idx == resolved.size() || (idx < follows_.size() && follows_[idx] == 0u)) {
						auto chained = checkStageChain(chain);
						if (hasError(chained)) {
							failure = std::move(chained);
							return {};
						}
						chain.clear();
					}

					if (idx < resolved.size()) {
						chain.emplace_back(stages_[idx]->ir->entry, resolved[idx]->interfaceEntries);
					}
				}
			}

			Vector<Vector<InterfaceEntry>> entries {};
			Vector<decltype(Module::types)> types {};
			Vector<decltype(Module::constants)> constants {};
			for (const auto& stage : resolved) {
				entries.emplace_back(stage->interfaceEntries);
				types.emplace_back(stage->mod.types);
				constants.emplace_back(stage->mod.constants);
			}

			auto layouts = assignPipelineLayout(entries, types, {});
			if (not layouts.has_value()) {
				failure = std::move(layouts).error();
				return {};
			}

			/* no collision with unmatched inputs: an adjacent input without a producer fails checkStageChain, non-adjacent stages copy nothing;
				 * a stage directly behind another ir stage reads its forward inputs at the producer's output locations (by id);
			 * the producer numbers outputs as the emitter does: interface order, locationCount each */
			for (size_t idx = 1uLL; idx < resolved.size(); ++idx) {
				if (idx < follows_.size() && follows_[idx] == 0u) {
					continue;
				}
				DenseMap<String, u32> produced {};
				u32 next = 0uL;
				for (const auto& entry : resolved[idx - 1uLL]->interfaceEntries) {
					if (entry.mode == BindMode::eForward && not entry.input && not entry.implicit && entry.cls != BindClass::eWorkgroup) {
						produced.insert_or_assign(entry.id, next);
						next += locationCount(resolved[idx - 1uLL]->mod.types, entry.type);
					}
				}

				Vector<String> ids {};
				for (const auto& entry : resolved[idx]->interfaceEntries) {
					if (entry.mode == BindMode::eForward && entry.input) {
						ids.emplace_back(entry.id);
					}
				}

				std::ranges::sort(ids);
				ids.erase(std::ranges::unique(ids).begin(), ids.end());
				auto& locations = (*layouts)[idx].inputLocations;
				for (size_t k = 0uLL; k < ids.size() && k < locations.size(); ++k) {
					if (const auto it = produced.find(ids[k]); it != produced.end()) {
						locations[k] = it->second;
					}
				}
			}

			auto specs = assignPipelineSpecConstants(constants, types);
			if (not specs.has_value()) {
				failure = std::move(specs).error();
				return {};
			}

			Vector<Intermediate> lowered {};
			lowered.reserve(resolved.size());
			for (size_t idx = 0uLL; idx < resolved.size(); ++idx) {
				(*layouts)[idx].specConstants = std::move((*specs)[idx]);

				DenseMap<String, u32> vertexOffsets {};
				DenseMap<String, s32> vertexFormats {};
				for (const auto& [id, offset, format] : vertexOffsetsOf(*stages_[idx])) {
					vertexOffsets.insert_or_assign(id, offset);
					if (format >= 0L) {
						vertexFormats.insert_or_assign(id, format);
					}
				}

				auto stage = lowerToIntermediate(
					resolved[idx]->mod,
					(*layouts)[idx],
					tier_,
					vertexOffsets,
					vertexFormats
				);
				if (not stage.has_value()) {
					failure = std::move(stage).error();
					return {};
				}
				lowered.emplace_back(std::move(stage).value());
			}

			return make_smr<const ResolvedPipeline>(
				new ResolvedPipeline { resolved, std::move(layouts).value(), std::move(lowered) }
			);
		}
	);

	if (pipeline == nullptr) {
		return std::unexpected(std::move(failure));
	}

	Vector<smr<StageDerivat>> derivats {};
	derivats.reserve(stages_.size());
	for (size_t idx = 0uLL; idx < stages_.size(); ++idx) {
		auto derivat = make_smr<StageDerivat>(
			nmpt<Stage> {},
			Vector<smr<Stage>> {},
			smr<StageModule> { nullptr },
			StageFlagBits { flags_[idx] }
		);
		derivat->setIntermediate(make_smr<Intermediate>(pipeline->lowered[idx]));
		derivats.emplace_back(std::move(derivat));
	}

	if (pipeline_ != nullptr) {
		*pipeline_ = std::move(pipeline);
	}
	return derivats;
}

Diagnostics hg::engine::accel::appendBindLayout(
	ref<const ResolvedPipeline> pipeline_,
	std::span<const smr<StageDerivat>> derivats_,
	ref<BindLayout> layout_
) {

	if (derivats_.size() != pipeline_.layouts.size()) {
		return fail(codes::asl("internal-inconsistent-pipeline"), "pipeline and variant counts differ");
	}

	/* every distinct slot of the pipeline, in (set, binding) order */
	Vector<const SlotAssignment*> slots {};
	for (const auto& layout : pipeline_.layouts) {
		for (const auto& slot : layout.slots) {
			if (std::ranges::none_of(slots, [&](const SlotAssignment* s_) { return s_->id == slot.id; })) {
				slots.emplace_back(&slot);
			}
		}
	}
	std::ranges::sort(
		slots,
		[](const SlotAssignment* l_, const SlotAssignment* r_) {
			return std::tie(l_->set, l_->binding) < std::tie(r_->set, r_->binding);
		}
	);

	for (const auto* slot : slots) {

		/* the symbol comes from whichever stage declares the id */
		const Symbol* symbol = nullptr;
		size_t owner = 0uLL;
		for (size_t idx = 0uLL; idx < derivats_.size() && symbol == nullptr; ++idx) {
			if (not std::ranges::contains(pipeline_.layouts[idx].slots, slot->id, &SlotAssignment::id)) {
				continue;
			}

			const auto intermediate = derivats_[idx]->getIntermediate();
			const auto iter = std::ranges::find_if(
				intermediate->rep.symbolTable,
				[&](ref<const uptr<Symbol>> s_) { return s_->symbolName == slot->id; }
			);

			if (iter != intermediate->rep.symbolTable.end()) {
				symbol = iter->get();
				owner = idx;
			}
		}
		if (symbol == nullptr) {
			continue;
		}

		if (layout_.groups.size() <= slot->set) {
			layout_.groups.resize(slot->set + 1uLL);
		}

		/* the pipeline compiler numbers bindings by position in the group */
		auto& elements = layout_.groups[slot->set].elements;
		if (elements.size() != slot->binding) {
			return fail(
				codes::asl("internal-inconsistent-pipeline"),
				"binding '" + slot->id + "' at set " + std::to_string(slot->set) + ", binding " +
				std::to_string(slot->binding) + " does not line up with the other bindings of the pipeline"
			);
		}
		elements.emplace_back(BindElement { nmpt<const Symbol> { symbol }, bindTypeOf(pipeline_.stages[owner]->interfaceEntries, slot->id).value_or(BindType::eUniformBuffer) });
	}

	for (size_t idx = 0uLL; idx < derivats_.size(); ++idx) {
		for (const auto& range : pipeline_.layouts[idx].push) {

			auto existing = std::ranges::find_if(
				layout_.constants,
				[&](ref<const PushConstant> c_) { return c_.offset == range.offset && c_.size == range.size; }
			);

			if (existing != layout_.constants.end()) {
				existing->stages |= derivats_[idx]->getFlagBits();
			} else {
				layout_.constants.emplace_back(derivats_[idx]->getFlagBits(), range.offset, range.size);
			}
		}
	}

	return {};
}

std::expected<PipelineArtifact, Diagnostics> hg::engine::accel::artifactOf(
	ref<const ResolvedPipeline> pipeline_,
	const std::span<const StageFlagBits> flags_
) {

	if (pipeline_.lowered.empty() || pipeline_.lowered.size() != flags_.size() || pipeline_.layouts.size() != flags_.size()) {
		return std::unexpected(fail(codes::asl("internal-inconsistent-pipeline"), "pipeline and flag counts differ"));
	}

	PipelineArtifact artifact {};
	for (size_t idx = 0uLL; idx < flags_.size(); ++idx) {
		if (stageBitOf(pipeline_.lowered[idx].interface.stage) != flags_[idx]) {
			return std::unexpected(
				fail(codes::asl("internal-inconsistent-pipeline"), "stage flag " + std::to_string(idx) + " does not match its interface stage")
			);
		}
		artifact.stages.emplace_back(pipeline_.lowered[idx].spirv);
		artifact.flags.emplace_back(flags_[idx]);
		artifact.interfaces.emplace_back(pipeline_.lowered[idx].interface);
	}

	/* every distinct slot of the pipeline, in (set, binding) order */
	Vector<const SlotAssignment*> slots {};
	for (const auto& layout : pipeline_.layouts) {
		for (const auto& slot : layout.slots) {
			if (std::ranges::none_of(slots, [&](const SlotAssignment* s_) { return s_->id == slot.id; })) {
				slots.emplace_back(&slot);
			}
		}
	}
	std::ranges::sort(
		slots,
		[](const SlotAssignment* l_, const SlotAssignment* r_) {
			return std::tie(l_->set, l_->binding) < std::tie(r_->set, r_->binding);
		}
	);

	for (const auto* slot : slots) {
		Opt<BindClass> cls {};
		for (const auto& desc : artifact.interfaces) {
			for (const auto& entry : desc.entries) {
				if (entry.mode == BindMode::eForward || entry.id != slot->id) {
					continue;
				}
				if (cls.has_value() && *cls != entry.cls) {
					return std::unexpected(
						fail(codes::asl("internal-inconsistent-pipeline"), "binding '" + slot->id + "' has conflicting classes across stages")
					);
				}
				cls = entry.cls;
			}
		}
		if (not cls.has_value()) {
			return std::unexpected(
				fail(codes::asl("internal-inconsistent-pipeline"), "binding '" + slot->id + "' is declared by no stage interface")
			);
		}
		if (*cls == BindClass::eNone || *cls == BindClass::ePushConstant || *cls == BindClass::eWorkgroup) {
			return std::unexpected(
				fail(codes::asl("internal-inconsistent-pipeline"), "binding '" + slot->id + "' is not a descriptor class")
			);
		}
		artifact.layout.emplace_back(LayoutRecordEntry { slot->id, slot->set, slot->binding, bindTypeOfClass(*cls) });
	}

	for (size_t idx = 0uLL; idx < flags_.size(); ++idx) {
		for (const auto& range : pipeline_.layouts[idx].push) {
			auto existing = std::ranges::find_if(
				artifact.constants,
				[&](ref<const PushConstant> c_) { return c_.offset == range.offset && c_.size == range.size; }
			);

			if (existing != artifact.constants.end()) {
				existing->stages |= flags_[idx];
			} else {
				artifact.constants.emplace_back(flags_[idx], range.offset, range.size);
			}
		}
	}

	/* the pipeline-wide numbering is by sorted id (`assignPipelineSpecConstants`) */
	for (const auto& layout : pipeline_.layouts) {
		for (const auto& constant : layout.specConstants) {
			if (std::ranges::none_of(artifact.specConstants, [&](ref<const SpecConstantRecord> r_) { return r_.id == constant.id; })) {
				artifact.specConstants.emplace_back(SpecConstantRecord { constant.id, constant.constantId });
			}
		}
	}
	std::ranges::sort(artifact.specConstants, {}, &SpecConstantRecord::id);
	for (size_t idx = 0uLL; idx < artifact.specConstants.size(); ++idx) {
		if (artifact.specConstants[idx].constantId != idx) {
			return std::unexpected(fail(codes::asl("internal-inconsistent-pipeline"), "spec constant ids are not dense"));
		}
	}

	/* shortcut: reads lowered rep, W14.2 replaces it with the ir-type version */
	const auto vertexAt = std::ranges::find(flags_, StageFlagBits::eVertex);
	if (vertexAt != flags_.end()) {
		const auto vertexIdx = static_cast<size_t>(vertexAt - flags_.begin());
		const auto& vertex = pipeline_.lowered[vertexIdx];
		for (const auto& entry : artifact.interfaces[vertexIdx].entries) {
			if (not isVertexAttribute(entry)) {
				continue;
			}

			const Variable* var = nullptr;
			const VkBindLocationAnnotation* location = nullptr;
			for (const auto& candidate : vertex.rep.globalScope.inbound) {
				const SymbolIdAnnotation* id = nullptr;
				const VkBindLocationAnnotation* first = nullptr;
				for (auto* cur = candidate->annotation.get(); cur != nullptr; cur = cur->next.get()) {
					if (cur->type == AnnotationType::eSymbolId) {
						id = static_cast<const SymbolIdAnnotation*>(cur);
					} else if (cur->type == AnnotationType::eVkBindLocation && first == nullptr) {
						first = static_cast<const VkBindLocationAnnotation*>(cur);
					}
				}
				if (id != nullptr && first != nullptr && id->symbolId == entry.id) {
					var = candidate.get();
					location = first;
					break;
				}
			}
			if (var != nullptr && location->vkSet != -1L) {
				return std::unexpected(
					fail(codes::asl("internal-inconsistent-pipeline"), "vertex input '" + entry.id + "' carries a descriptor set")
				);
			}
			if (var == nullptr || location->vkLocation < 0L || location->vkOffset < 0L) {
				return std::unexpected(
					fail(codes::asl("missing-vertex-offset"), "vertex input '" + entry.id + "' has no vertex location")
				);
			}

			const auto format = vertexFormatOf(var->type.scalarType, location->vkFormat);
			if (format == vk::Format::eUndefined) {
				return std::unexpected(fail(codes::asl("internal-inconsistent-pipeline"), "vertex input '" + entry.id + "' has no vertex format"));
			}

			artifact.vertexInput.attributes.emplace_back(
				VertexAttributeRecord {
					entry.id,
					static_cast<u32>(location->vkLocation),
					static_cast<u32>(location->vkOffset),
					static_cast<u32>(format)
				}
			);
		}

		if (not artifact.vertexInput.attributes.empty()) {
			// shortcut: stride guessed from uivertex/vertex, upgrade when packed vertex layouts land (carry VertexBufferView.stride into the key)
			const auto ui = std::ranges::any_of(
				artifact.vertexInput.attributes,
				[](ref<const VertexAttributeRecord> a_) { return a_.format == static_cast<u32>(vk::Format::eR8G8B8A8Unorm); }
			);
			artifact.vertexInput.stride = static_cast<u32>(ui ? sizeof(graphics::uivertex) : sizeof(graphics::vertex));
		}
	}

	if (not isValidArtifact(artifact)) {
		return std::unexpected(fail(codes::asl("internal-inconsistent-pipeline"), "the artifact violates the loader rules"));
	}

	return artifact;
}
