module;

module Engine.Accel.Lang;

import Engine.Common;
import std;

using namespace hg::engine::accel::lang;
using namespace hg;

namespace {
	constexpr Type objectType { .category = TypeCategory::eObject, .objectType = ObjectType::eUnknown };

	[[nodiscard]] Type scalarType(ScalarType scalar_) {
		return Type { .category = TypeCategory::eScalar, .scalarType = scalar_ };
	}

	[[nodiscard]] Type legacyScalar(ref<const ir::TypeDesc> desc_) {
		using enum ScalarType;
		switch (desc_.scalar) {
			// legacy types have no bool; a GLSL bool is 32 bits wide
			case ir::ScalarKind::eBool: return scalarType(eU32);
			case ir::ScalarKind::eUInt: {
				return desc_.bits == 8uL ?
					scalarType(eU8) :
					desc_.bits == 16uL ?
					scalarType(eU16) :
					desc_.bits == 32uL ?
					scalarType(eU32) :
					desc_.bits == 64uL ?
					scalarType(eU64) :
					objectType;
			}
			case ir::ScalarKind::eInt: {
				return desc_.bits == 8uL ?
					scalarType(eS8) :
					desc_.bits == 16uL ?
					scalarType(eS16) :
					desc_.bits == 32uL ?
					scalarType(eS32) :
					desc_.bits == 64uL ?
					scalarType(eS64) :
					objectType;
			}
			case ir::ScalarKind::eFloat: {
				return desc_.bits == 16uL ?
					scalarType(eF16) :
					desc_.bits == 32uL ?
					scalarType(eF32) :
					desc_.bits == 64uL ?
					scalarType(eF64) :
					objectType;
			}
			default: {
				return objectType;
			}
		}
	}
}

Type ir::legacyType(ref<const Vector<TypeDesc>> types_, const TypeRef ref_) {
	if (ref_.index >= types_.size()) {
		return objectType;
	}

	const auto& desc = types_[ref_.index];
	switch (desc.kind) {
		case ir::TypeKind::eScalar: {
			return legacyScalar(desc);
		}
		case ir::TypeKind::eVector: {
			const auto element = legacyScalar(desc);
			if (desc.scalar == ir::ScalarKind::eBool || element.category != TypeCategory::eScalar || desc.n < 2uL || desc.n > 4uL) {
				return objectType;
			}

			return scalarType(vectorOf(element.scalarType, static_cast<u8>(desc.n)));
		}
		case ir::TypeKind::eMatrix: {
			const auto element = legacyScalar(desc);
			if (desc.scalar != ir::ScalarKind::eFloat || element.category != TypeCategory::eScalar) {
				return objectType;
			}

			const auto matrix = matrixOf(element.scalarType, static_cast<u8>(desc.n), static_cast<u8>(desc.m));
			return matrix == element.scalarType ? objectType : scalarType(matrix);
		}
		case ir::TypeKind::eTexture: {
			using enum TextureType;
			const auto texture = desc.dim == ir::TextureDim::e1D ?
				eTexture1d :
				desc.dim == ir::TextureDim::e3D ?
				eTexture3d :
				desc.dim == ir::TextureDim::eCube ?
				eTextureCube :
				eTexture2d;// legacy has no array dim
			return Type { .category = TypeCategory::eTexture, .textureType = texture };
		}
		case ir::TypeKind::eImage: {
			return Type { .category = TypeCategory::eTexture, .textureType = TextureType::eTexture2d };
		}
		case ir::TypeKind::eSampler: {
			return Type { .category = TypeCategory::eObject, .objectType = ObjectType::eSampler };
		}
		case ir::TypeKind::eArray:
		case ir::TypeKind::eRegion:
		case ir::TypeKind::eStruct:
		default: {
			return objectType;
		}
	}
}

Result<Intermediate, ir::Diagnostics> ir::lowerToIntermediate(
	ref<const Module> resolved_,
	ref<const Layout> layout_,
	Tier tier_,
	ref<const DenseMap<String, u32>> vertexOffsets_
) {

	auto lowered = lowerReferences(resolved_);
	if (not lowered.has_value()) {
		return Unexpected { std::move(lowered.error()) };
	}

	// lowering appends nodes and drops or remaps reference-taking functions; interface and layout never index functions, so those of `resolved_` still apply
	Intermediate im {};
	auto emitted = spirv::emit(*lowered, layout_, tier_);
	auto diags = std::move(emitted.diagnostics);
	im.spirv = std::move(emitted.words);
	im.interface = describeInterface(resolved_);
	im.interface.subgroupOperations = std::move(emitted.subgroupOperations);
	im.interface.maximalReconvergence = emitted.maximalReconvergence;

	for (const auto& entry : computeInterface(resolved_)) {
		if (entry.mode == BindMode::eForward && entry.input && resolved_.entry == EntryKind::eVertex && not vertexOffsets_.contains(entry.id)) {
			diags.push_back(Diagnostic::error(codes::asl("missing-vertex-offset"), "vertex input '" + entry.id + "' has no vertex offset"));
		}
	}

	if (tier_ == Tier::eDeep) {
		diags.append_range(checkAssumedSubgroupSize(resolved_));
	}

	// emitter warnings pass through; only errors fail lowering
	if (std::ranges::any_of(diags, [](const auto& d_) { return d_.severity() == ir::Severity::eError; })) {
		return Unexpected { std::move(diags) };
	}

	im.ir = make_smr<const Module>(new Module { resolved_ });
	im.warnings = std::move(diags);
	return im;
}
