module;

module Engine.Accel.Lang;

import std;

using namespace hg::engine::accel::lang;
using namespace hg;

namespace {
	constexpr u32 maxDepth = 256uL;
	constexpr size_t maxKey = 4096uz;
	constexpr u64 maxSize = std::numeric_limits<u32>::max();

	[[nodiscard]] constexpr u64 roundUp(u64 value_, u64 align_) {
		return (value_ + align_ - 1uLL) / align_ * align_;
	}

	[[nodiscard]] constexpr u32 clamp32(u64 value_) {
		return static_cast<u32>(std::min(value_, maxSize));
	}

	/* std430 facts of one type; `key` is its structural identity (empty when too long or not laid out) */
	struct Info {
		u64 valid : 1 = 0uLL;
		u64 unsized : 1 = 0uLL;
		u64 opaque : 1 = 0uLL;
		/* an array of opaque elements: a descriptor array, valid at the binding's top level only */
		u64 descriptorArray : 1 = 0uLL;
		/* at most maxSize */
		u64 locations : 60 = 1uLL;
		/* descriptors of a slot: 1 for a single binding, N for a sized array, 0 for a runtime array */
		u32 count = 1uL;
		u64 size = 0uLL;
		u64 align = 1uLL;
		String key;
	};

	class Types {
	public:
		explicit Types(ref<const Vector<ir::TypeDesc>> types_, bool std140_ = false) :
			_types(types_),
			_std140(std140_),
			_memo(types_.size()),
			_state(types_.size(), State::eNew) {}

		[[nodiscard]] ref<const Info> of(ir::TypeRef ref_) {
			return info(ref_.index, 0uL);
		}

		[[nodiscard]] ref<const ir::TypeDesc> desc(ir::TypeRef ref_) const {
			return _types[ref_.index];
		}

	private:
		enum class State : u8 {
			eNew,
			eOpen,
			eDone
		};

		ref<const Vector<ir::TypeDesc>> _types;
		/* std140: array strides, matrix columns and struct alignment rounded up to 16 */
		bool _std140;
		Vector<Info> _memo;
		Vector<State> _state;
		Info _invalid {};

		/* returns a ref into `_memo`, which never reallocates */
		[[nodiscard]] ref<const Info> info(u32 index_, u32 depth_) {
			// an open type is on the current path: a cycle
			if (index_ >= _types.size() || depth_ > maxDepth || _state[index_] == State::eOpen) {
				return _invalid;
			}
			if (_state[index_] == State::eNew) {
				_state[index_] = State::eOpen;
				auto result = compute(_types[index_], depth_);
				if (not result.valid || result.size > maxSize) {
					result = Info {};
				}
				if (result.key.size() > maxKey) {
					result.key.clear();
				}
				_memo[index_] = std::move(result);
				_state[index_] = State::eDone;
			}
			return _memo[index_];
		}

		[[nodiscard]] static Info scalar(ref<const ir::TypeDesc> desc_) {
			Info out {};
			if (desc_.scalar == ir::ScalarKind::eBool) {
				out = Info { .valid = true, .size = 4uLL, .align = 4uLL, .key = "bool" };
			} else if (desc_.bits == 8uL || desc_.bits == 16uL || desc_.bits == 32uL || desc_.bits == 64uL) {
				const auto prefix = desc_.scalar == ir::ScalarKind::eFloat ? "f" : desc_.scalar == ir::ScalarKind::eInt ? "s" : "u";
				out = Info {
					.valid = true, .size = desc_.bits / 8uLL, .align = desc_.bits / 8uLL, .key = prefix + std::to_string(desc_.bits)
				};
			}
			return out;
		}

		/* n components of `component_` */
		[[nodiscard]] static Info vector(ref<const Info> component_, u32 n_) {
			if (not component_.valid || n_ < 2uL || n_ > 4uL) {
				return Info {};
			}
			const auto c = component_.size;
			return Info {
				.valid = true,
				.locations = c == 8uLL && n_ >= 3uL ? 2uLL : 1uLL,
				.size = n_ * c,
				.align = (n_ == 3uL ? 4uLL : n_) * c,
				.key = component_.key + "vec" + std::to_string(n_)
			};
		}

		[[nodiscard]] static Info matrix(ref<const ir::TypeDesc> desc_, bool std140_) {
			const auto column = vector(scalar(desc_), desc_.m);
			if (not column.valid || desc_.n < 2uL || desc_.n > 4uL) {
				return Info {};
			}
			// column stride = column alignment (vec3 columns pad to 16)
			const auto stride = std140_ ? roundUp(column.align, 16uLL) : column.align;
			return Info {
				.valid = true,
				.locations = desc_.n * column.locations,
				.size = desc_.n * stride,
				.align = stride,
				.key = scalar(desc_).key + "mat" + std::to_string(desc_.n) + "x" + std::to_string(desc_.m)
			};
		}

		[[nodiscard]] Info array(ref<const ir::TypeDesc> desc_, u32 depth_) {
			const auto& element = info(desc_.element.index, depth_ + 1uL);
			const auto key = element.key.empty() ?
				String {} :
				element.key + "[" + (desc_.count == 0uL ? String {} : std::to_string(desc_.count)) + "]";
			if (element.valid && element.opaque && not element.descriptorArray) {
				return Info {
					.valid = true,
					.opaque = true,
					.descriptorArray = true,
					.count = desc_.count,
					.key = key
				};
			}
			if (not element.valid || element.unsized || element.opaque) {
				return Info {};
			}
			const auto stride = roundUp(roundUp(element.size, element.align), _std140 ? 16uLL : 1uLL);
			const auto count = desc_.count == 0uL ? 1uLL : desc_.count;
			return Info {
				.valid = true,
				.unsized = desc_.count == 0uL,
				// element locations are at most maxSize, so the product fits u64
				.locations = std::min(count * element.locations, maxSize),
				.size = desc_.count * stride,
				.align = _std140 ? roundUp(element.align, 16uLL) : element.align,
				.key = key
			};
		}

		[[nodiscard]] Info structure(ref<const ir::TypeDesc> desc_, u32 depth_) {
			Info out { .valid = true, .key = "{" };
			u64 end = 0uLL;
			for (auto i = 0uz; i < desc_.fields.size(); ++i) {
				const auto& field = desc_.fields[i];
				const auto& member = info(field.type.index, depth_ + 1uL);
				// unsized only as the last member and only as a direct runtime array
				const auto badUnsized = member.unsized &&
					(i + 1uz != desc_.fields.size() || _types[field.type.index].kind != ir::TypeKind::eArray);
				if (not member.valid || member.opaque || badUnsized || roundUp(end, member.align) + member.size > maxSize) {
					out.valid = false;
					break;
				}
				end = roundUp(end, member.align) + member.size;
				out.align = std::max(out.align, member.align);
				out.unsized = member.unsized;
				if (member.key.empty() || out.key.size() > maxKey) {
					out.key.clear();
				} else if (not out.key.empty()) {
					out.key += field.name + ":" + member.key + ";";
				}
			}
			if (not out.key.empty()) {
				out.key += "}";
			}
			if (_std140) {
				out.align = roundUp(out.align, 16uLL);
			}
			out.size = roundUp(end, out.align);
			return out;
		}

		[[nodiscard]] Info compute(ref<const ir::TypeDesc> desc_, u32 depth_) {
			using enum ir::TypeKind;
			if (desc_.kind == eScalar) {
				return scalar(desc_);
			}
			if (desc_.kind == eVector) {
				return vector(scalar(desc_), desc_.n);
			}
			if (desc_.kind == eMatrix) {
				return matrix(desc_, _std140);
			}
			if (desc_.kind == eArray) {
				return array(desc_, depth_);
			}
			if (desc_.kind == eStruct) {
				return structure(desc_, depth_);
			}
			if (desc_.kind == eTexture) {
				return Info { .valid = true, .opaque = true, .key = "texture" + std::to_string(static_cast<u32>(desc_.dim)) };
			}
			if (desc_.kind == eSampler) {
				return Info { .valid = true, .opaque = true, .key = "sampler" };
			}
			if (desc_.kind == eImage) {
				return Info { .valid = true, .opaque = true, .key = "image" + std::to_string(static_cast<u32>(desc_.dim)) + desc_.name };
			}
			return Info {};
		}
	};

	enum class Category : u8 {
		eSkip,
		eSlot,
		ePush,
		eForward
	};

	[[nodiscard]] Category categoryOf(ref<const ir::InterfaceEntry> entry_) {
		if (entry_.mode == ir::BindMode::eForward) {
			return entry_.input ? Category::eForward : Category::eSkip;
		}
		if (entry_.cls == ir::BindClass::ePushConstant) {
			return Category::ePush;
		}
		const auto resource = (entry_.cls >= ir::BindClass::eUniformBuffer && entry_.cls <= ir::BindClass::eSampler) ||
			entry_.cls == ir::BindClass::eStorageImage;
		return resource ? Category::eSlot : Category::eSkip;
	}

	struct Item {
		const ir::InterfaceEntry* entry;
		const Info* info;
	};

	/* sorts by (id, class, type key, size, locations, valid) and keeps the first per id */
	void collapse(ref<Vector<Item>> items_) {
		// bitfields cannot be tied, so locations and valid are copied
		const auto rank = [](ref<const Item> item_) {
			return std::tuple<ref<const String>, ir::BindClass, ref<const String>, u64, u64, u64>(
				item_.entry->id,
				item_.entry->cls,
				item_.info->key,
				item_.info->size,
				item_.info->locations,
				item_.info->valid
			);
		};
		std::ranges::sort(items_, [&](ref<const Item> a_, ref<const Item> b_) { return rank(a_) < rank(b_); });
		const auto dup = std::ranges::unique(items_, [](ref<const Item> a_, ref<const Item> b_) { return a_.entry->id == b_.entry->id; });
		items_.erase(dup.begin(), dup.end());
	}

	/* next free binding per set, sorted by set */
	class Tops {
		Vector<std::pair<u32, u32>> _tops;

		[[nodiscard]] auto find(u32 set_) {
			return std::ranges::lower_bound(_tops, set_, {}, &std::pair<u32, u32>::first);
		}

	public:
		[[nodiscard]] u32 of(u32 set_) {
			const auto it = find(set_);
			return it != _tops.end() && it->first == set_ ? it->second : 0uL;
		}

		void raise(u32 set_, u32 top_) {
			const auto it = find(set_);
			if (it != _tops.end() && it->first == set_) {
				it->second = std::max(it->second, top_);
			} else {
				_tops.insert(it, { set_, top_ });
			}
		}

		[[nodiscard]] u32 highestSet() const {
			return _tops.empty() ? 0uL : _tops.back().first;
		}
	};
}

namespace {
	[[nodiscard]] Vector<u32> memberOffsets(ref<const Vector<ir::TypeDesc>> types_, ir::TypeRef struct_, bool std140_, u32 start_) {
		Types types { types_, std140_ };
		const auto& info = types.of(struct_);
		if (not info.valid || types.desc(struct_).kind != ir::TypeKind::eStruct) {
			return {};
		}
		Vector<u32> offsets {};
		u64 end = start_;
		for (const auto& field : types.desc(struct_).fields) {
			const auto& member = types.of(field.type);
			const auto offset = roundUp(end, member.align);
			offsets.emplace_back(clamp32(offset));
			end = offset + member.size;
		}
		return offsets;
	}
}

Opt<u32> ir::bindlessBinding(StringView id_) noexcept {
	const auto it = std::ranges::find(bindlessIds, id_);
	if (it == bindlessIds.end()) {
		return None;
	}

	return SomeVal<u32>(static_cast<u32>(it - bindlessIds.begin()));
}

Vector<u32> ir::std430Offsets(ref<const Vector<TypeDesc>> types_, TypeRef struct_, u32 start_) {
	return memberOffsets(types_, struct_, false, start_);
}

Vector<u32> ir::std140Offsets(ref<const Vector<TypeDesc>> types_, TypeRef struct_) {
	return memberOffsets(types_, struct_, true, 0uL);
}

u32 ir::arrayStride(ref<const Vector<TypeDesc>> types_, TypeRef array_, bool std140_) {
	Types types { types_, std140_ };
	if (not types.of(array_).valid || types.desc(array_).kind != TypeKind::eArray) {
		return 0uL;
	}
	const auto& element = types.of(types.desc(array_).element);
	return clamp32(roundUp(roundUp(element.size, element.align), std140_ ? 16uLL : 1uLL));
}

u32 ir::matrixStride(ref<const Vector<TypeDesc>> types_, TypeRef matrix_, bool std140_) {
	Types types { types_, std140_ };
	const auto& info = types.of(matrix_);
	return info.valid && types.desc(matrix_).kind == TypeKind::eMatrix ? clamp32(info.align) : 0uL;
}

u32 ir::locationCount(ref<const Vector<TypeDesc>> types_, TypeRef type_) {
	Types types { types_ };
	const auto& info = types.of(type_);
	return info.valid ? clamp32(std::max(info.locations, 1uLL)) : 1uL;
}

ir::Layout ir::assignLayout(
	ref<const Vector<InterfaceEntry>> entries_,
	ref<const Vector<TypeDesc>> types_,
	ref<const LayoutWeights> weights_,
	ref<const Vector<Layout>> existing_
) {
	Types types { types_ };
	Vector<Item> resources {};
	Vector<Item> forward {};
	for (const auto& entry : entries_) {
		const auto category = categoryOf(entry);
		if (category == Category::eSkip) {
			continue;
		}
		auto& into = category == Category::eForward ? forward : resources;
		into.emplace_back(Item { &entry, &types.of(entry.type) });
	}
	collapse(resources);
	collapse(forward);

	Layout layout {};

	// push ranges, id order
	u64 cursor = 0uLL;
	for (const auto& item : resources) {
		if (item.entry->cls != BindClass::ePushConstant) {
			continue;
		}
		const auto& info = *item.info;
		const auto fixed = info.valid && not info.unsized && not info.opaque;
		const auto offset = roundUp(cursor, std::max(fixed ? info.align : 1uLL, 4uLL));
		const auto size = fixed ? roundUp(info.size, 4uLL) : 0uLL;
		layout.push.emplace_back(PushRange { item.entry->id, clamp32(offset), clamp32(size), info.key });
		cursor = offset + size;
	}

	// slots: class grouping, then id; identity = class and type key. Bindless ids are placed at once, in set 0
	Vector<std::pair<Item, String>> slots {};
	for (const auto& item : resources) {
		if (item.entry->cls == BindClass::ePushConstant) {
			continue;
		}
		const auto& key = item.info->key;
		auto identity = key.empty() ? String {} : std::to_string(static_cast<u32>(item.entry->cls)) + ":" + key;
		if (const auto binding = bindlessBinding(item.entry->id); binding.has_value()) {
			layout.slots.push_back(SlotAssignment { item.entry->id, 0uL, *binding, std::move(identity), item.info->count });

		} else {
			slots.emplace_back(item, std::move(identity));
		}
	}

	// first set of the other slots
	const u32 base = layout.slots.empty() ? 0uL : 1uL;
	std::ranges::stable_sort(slots, {}, [](ref<const std::pair<Item, String>> slot_) { return slot_.first.entry->cls; });

	// reuse candidates: every distinct slot of the existing layouts with an identity, sorted
	Vector<const SlotAssignment*> pool {};
	for (const auto& other : existing_) {
		// a bindless layout starts its other sets at 1; reusing them without bindless ids would leave set 0 empty
		if (base == 0uL && std::ranges::any_of(other.slots, [](ref<const SlotAssignment> slot_) {
			return bindlessBinding(slot_.id).has_value();
		})) {
			continue;
		}

		for (const auto& slot : other.slots) {
			// ~0 would overflow the next free binding
			if (not slot.identity.empty() && slot.set != ~0uL && slot.binding != ~0uL && slot.set >= base &&
				not bindlessBinding(slot.id).has_value()) {
				pool.emplace_back(&slot);
			}
		}
	}
	const auto poolKey = [](const SlotAssignment* s_) { return std::tie(s_->set, s_->binding, s_->identity, s_->id); };
	std::ranges::sort(pool, [&](auto a_, auto b_) { return poolKey(a_) < poolKey(b_); });
	const auto dup = std::ranges::unique(pool, [&](auto a_, auto b_) { return poolKey(a_) == poolKey(b_); });
	pool.erase(dup.begin(), dup.end());

	Tops tops {};
	Vector<std::pair<u32, u32>> taken {};
	const auto isTaken = [&](u32 set_, u32 binding_) {
		return std::ranges::binary_search(taken, std::pair { set_, binding_ });
	};
	const auto take = [&](ref<const std::pair<Item, String>> slot_, u32 set_, u32 binding_) {
		taken.insert(std::ranges::lower_bound(taken, std::pair { set_, binding_ }), { set_, binding_ });
		tops.raise(set_, binding_ + 1uL);
		layout.slots.emplace_back(SlotAssignment { slot_.first.entry->id, set_, binding_, slot_.second, slot_.first.info->count });
	};

	// 1. reuse, globally fewest skips first, so a reuse is not charged for a hole a later reuse fills
	Vector<bool> reused(slots.size(), false);
	for (;;) {
		const SlotAssignment* best = nullptr;
		std::tuple<u32, bool, u32, u32, size_t> bestRank {};
		for (size_t i = 0uz; i < slots.size(); ++i) {
			const auto& [item, identity] = slots[i];
			if (reused[i] || identity.empty()) {
				continue;
			}
			for (const auto* candidate : pool) {
				if (candidate->identity != identity || isTaken(candidate->set, candidate->binding)) {
					continue;
				}
				const auto top = tops.of(candidate->set);
				const u32 skipped = candidate->binding > top ? candidate->binding - top : 0uL;
				const auto rank = std::tuple<u32, bool, u32, u32, size_t>(
					skipped,
					candidate->id != item.entry->id,
					candidate->set,
					candidate->binding,
					i
				);
				if (best == nullptr || rank < bestRank) {
					best = candidate;
					bestRank = rank;
				}
			}
		}
		if (best == nullptr || not(weights_.unusedSlotCost * static_cast<float>(std::get<0>(bestRank)) < weights_.extraLayoutCost)) {
			break;
		}
		const auto i = std::get<4>(bestRank);
		reused[i] = true;
		take(slots[i], best->set, best->binding);
	}
	Vector<const std::pair<Item, String>*> fresh {};
	for (size_t i = 0uz; i < slots.size(); ++i) {
		if (not reused[i]) {
			fresh.emplace_back(&slots[i]);
		}
	}

	// 2. new bindings; the skip cost is the holes actually left in the base set (taken entries are unique and below its top)
	const auto takenInBase = std::ranges::count(taken, base, &std::pair<u32, u32>::first);
	const auto skipCost = weights_.unusedSlotCost * static_cast<float>(tops.of(base) - static_cast<u32>(takenInBase));
	u32 set = base;
	if (not fresh.empty() && weights_.extraSetCost < skipCost && tops.highestSet() != ~0uL) {
		set = tops.highestSet() + 1uL;
	}
	for (const auto* slot : fresh) {
		take(*slot, set, tops.of(set));
	}

	std::ranges::sort(layout.slots, {}, [](ref<const SlotAssignment> s_) { return std::pair { s_.set, s_.binding }; });

	// forward input locations, id order
	u64 location = 0uLL;
	for (const auto& item : forward) {
		layout.inputLocations.emplace_back(clamp32(location));
		location += item.info->valid ? std::max(item.info->locations, 1uLL) : 1uLL;
	}
	return layout;
}

namespace {
	[[nodiscard]] ir::Diagnostics failure(const ref<const hg::engine::diag::DiagnosticCodeInfo> code_, String message_) {
		return ir::Diagnostics { ir::Diagnostic::error(code_, std::move(message_)) };
	}

	[[nodiscard]] String stageName(size_t index_) {
		return "stage " + std::to_string(index_);
	}

	template <typename Range_>
	[[nodiscard]] bool hasId(const Range_& range_, const String& id_) {
		return std::ranges::any_of(range_, [&](const auto& e_) { return e_.id == id_; });
	}

	/* appends the type table with every type reference moved behind the tables before */
	void appendTypes(Vector<ir::TypeDesc>& into_, const Vector<ir::TypeDesc>& types_) {
		const auto base = static_cast<u32>(into_.size());
		const auto shift = [&](ir::TypeRef& ref_) {
			if (ref_.index < types_.size()) {
				ref_.index += base;
			}
		};
		for (auto desc : types_) {
			shift(desc.element);
			for (auto& field : desc.fields) {
				shift(field.type);
			}
			into_.emplace_back(std::move(desc));
		}
	}
}

Result<Vector<ir::Layout>, ir::Diagnostics> ir::assignPipelineLayout(
	std::span<const Vector<InterfaceEntry>> stages_,
	std::span<const Vector<TypeDesc>> types_,
	ref<const LayoutWeights> weights_
) {
	if (stages_.size() != types_.size()) {
		return Unexpected { failure(codes::asl("internal-inconsistent-layout"), "pipeline layout needs one type table per stage") };
	}

	Vector<Layout> own {};
	for (size_t i = 0uz; i < stages_.size(); ++i) {
		own.emplace_back(assignLayout(stages_[i], types_[i], weights_));
	}

	Diagnostics errors {};
	for (size_t i = 0uz; i < own.size(); ++i) {
		for (size_t j = i + 1uz; j < own.size(); ++j) {
			const auto clash = [&](const String& id_, StringView what_) {
				errors.append_range(
					failure(
						codes::asl("binding-slot-conflict"),
						"binding '" + id_ + "' " + String { what_ } + " in " + ::stageName(i) + " and " + ::stageName(j)
					)
				);
			};
			for (const auto& slot : own[i].slots) {
				const auto other = std::ranges::find(own[j].slots, slot.id, &SlotAssignment::id);
				if (other != own[j].slots.end() && other->identity != slot.identity) {
					clash(slot.id, "has another class or type");
				} else if (hasId(own[j].push, slot.id)) {
					clash(slot.id, "is a bind in one and a push constant in the other");
				}
			}
			for (const auto& range : own[i].push) {
				const auto other = std::ranges::find(own[j].push, range.id, &PushRange::id);
				if (other != own[j].push.end() && (other->size != range.size || other->identity != range.identity)) {
					clash(range.id, "has another push type or size");
				} else if (hasId(own[j].slots, range.id)) {
					clash(range.id, "is a push constant in one and a bind in the other");
				}
			}
		}
	}
	if (not errors.empty()) {
		return Unexpected { std::move(errors) };
	}

	// one pass over the union
	Vector<InterfaceEntry> entries {};
	Vector<TypeDesc> types {};
	for (size_t i = 0uz; i < stages_.size(); ++i) {
		const auto base = static_cast<u32>(types.size());
		for (auto entry : stages_[i]) {
			if (not hasId(own[i].slots, entry.id) && not hasId(own[i].push, entry.id)) {
				continue;
			}
			if (entry.type.index < types_[i].size()) {
				entry.type.index += base;
			}
			entries.emplace_back(std::move(entry));
		}
		appendTypes(types, types_[i]);
	}
	const auto merged = assignLayout(entries, types, weights_);

	Vector<Layout> result {};
	for (auto& stage : own) {
		Layout layout {};
		for (const auto& slot : merged.slots) {
			if (hasId(stage.slots, slot.id)) {
				layout.slots.emplace_back(slot);
			}
		}
		for (const auto& range : merged.push) {
			if (hasId(stage.push, range.id)) {
				layout.push.emplace_back(range);
			}
		}
		layout.inputLocations = std::move(stage.inputLocations);
		result.emplace_back(std::move(layout));
	}
	return result;
}

Result<Vector<Vector<ir::SpecConstant>>, ir::Diagnostics> ir::assignPipelineSpecConstants(
	std::span<const Vector<ConstantDecl>> constants_,
	std::span<const Vector<TypeDesc>> types_
) {
	if (constants_.size() != types_.size()) {
		return Unexpected {
			failure(codes::asl("internal-inconsistent-layout"), "pipeline spec constants need one type table per stage")
		};
	}

	struct Seen {
		String id;
		String key;
		size_t stage;
	};

	Vector<Seen> seen {};
	Diagnostics errors {};
	for (size_t i = 0uz; i < constants_.size(); ++i) {
		Types types { types_[i] };
		for (const auto& constant : constants_[i]) {
			if (not constant.specId.has_value()) {
				continue;
			}
			auto key = types.of(constant.type).key;
			const auto it = std::ranges::find(seen, *constant.specId, &Seen::id);
			if (it == seen.end()) {
				seen.emplace_back(Seen { *constant.specId, std::move(key), i });
			} else if (it->key != key) {
				errors.append_range(
					failure(
						codes::asl("spec-constant-conflict"),
						"spec constant '" + *constant.specId + "' has another type in " + ::stageName(it->stage) + " and " +
						::stageName(i)
					)
				);
			}
		}
	}
	if (not errors.empty()) {
		return Unexpected { std::move(errors) };
	}

	std::ranges::sort(seen, {}, &Seen::id);

	Vector<Vector<SpecConstant>> result {};
	for (const auto& constants : constants_) {
		Vector<SpecConstant> own {};
		for (const auto& constant : constants) {
			if (constant.specId.has_value()) {
				const auto id = static_cast<u32>(std::ranges::lower_bound(seen, *constant.specId, {}, &Seen::id) - seen.begin());
				own.emplace_back(SpecConstant { *constant.specId, id });
			}
		}
		std::ranges::sort(own, {}, &SpecConstant::id);
		own.erase(std::ranges::unique(own, {}, &SpecConstant::id).begin(), own.end());
		result.emplace_back(std::move(own));
	}
	return result;
}

Vector<ir::SpecConstant> ir::assignSpecConstants(ref<const Vector<ConstantDecl>> constants_) {
	Vector<String> ids {};
	for (const auto& constant : constants_) {
		if (constant.specId.has_value()) {
			ids.emplace_back(*constant.specId);
		}
	}
	std::ranges::sort(ids);
	ids.erase(std::ranges::unique(ids).begin(), ids.end());

	Vector<SpecConstant> result {};
	for (auto i = 0uz; i < ids.size(); ++i) {
		result.emplace_back(SpecConstant { ids[i], static_cast<u32>(i) });
	}
	return result;
}
