#pragma once

#include "../Vocabulary/Access.hpp"
#include "../Vocabulary/FeatureId.hpp"
#include "../Vocabulary/GraphPolicy.hpp"
#include "../Vocabulary/Lifetime.hpp"
#include "../Vocabulary/PassKind.hpp"
#include "../Vocabulary/ResourceDesc.hpp"
#include "../Vocabulary/Unwritten.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::engine::render::graph {
	namespace codes {
		inline constexpr diag::DiagnosticCodeInfo table[] = {
			{ { { { "RG" } }, 1 }, "missing-provider", "an enabled or required feature has no providing block" },
			{ { { { "RG" } }, 2 }, "read-without-writer", "a pass reads a resource version that nothing writes" },
			{ { { { "RG" } }, 3 }, "unordered-writers", "two passes write one resource with no order between them" },
			{ { { { "RG" } }, 4 }, "incompatible-description", "two resources of one name have incompatible descriptions" },
			{ { { { "RG" } }, 5 }, "diverge-access-conflict", "conflicting access to one resource inside a diverge zone" },
			{ { { { "RG" } }, 6 }, "partial-first-write", "the first write of a transient does not fully initialise it" },
			{ { { { "RG" } }, 7 }, "duplicate-provider", "two registered blocks provide the same feature" },
			{ { { { "RG" } }, 8 }, "previous-not-history", "previous() names a resource that is not a history resource" },
			{ { { { "RG" } }, 9 }, "run-policy-transient-output", "a pass that may skip frames writes a transient resource" },
			{ { { { "RG" } }, 10 }, "missing-resting-state", "a persistent, history or imported resource declares no resting state" },
			{ { { { "RG" } }, 11 }, "invalid-unwritten-policy", "a resource's Unwritten policy does not fit its lifetime" },
			{ { { { "RG" } }, 12 }, "switch-interleave", "a pass outside a switch both depends on and feeds it, so the switch cannot run as one block" },
			{ { { { "RG" } }, 13 }, "invalid-resource-size", "an image scale or a buffer growth is not a finite number in range" },
			{ { { { "RG" } }, 14 }, "run-policy-needs-persistent-output", "a pass that skips by policy writes no persistent resource, or an on-change pass writes a non-persistent one" },
			{ { { { "RG" } }, 15 }, "on-change-needs-imported-trigger", "an on-change pass has no trigger, or its trigger is not an imported resource" },
			{ { { { "RG" } }, 16 }, "unknown-provided-bind", "a pass provides a bind id its effect interface does not have" },
			{ { { { "RG" } }, 17 }, "view-mask-exceeds-layers", "a pass's view mask has a bit at or above the layer count of an attachment it writes" },
			{ { { { "RG" } }, 18 }, "unmapped-attachment-format", "a pass writes an attachment whose format has no engine TextureFormat" },
			{ { { { "RG" } }, 19 }, "mixed-attachment-samples", "a pass's attachments differ in sample count" },
			{ { { { "RG" } }, 20 }, "blend-count-mismatch", "a pass declares a blend list whose size differs from its colour attachment count" },
			{ { { { "RG" } }, 21 }, "conflicting-redeclaration", "two declarations of one resource name differ in lifetime, Unwritten policy, resting state or cube/clear presence" },
			{ { { { "RG" } }, 22 }, "write-against-slot-order", "a pass's access of a resource version is placed later in the shape than the writer of the next version" },
			{ { { { "RG" } }, 23 }, "readback-unsupported-resource", "a readback names a resource that is neither an image nor a buffer" },
			{ { { { "RG" } }, 24 }, "readback-lifetime-without-readback", "a resource with the readback lifetime is not the target of a readback" },
			{ { { { "RG" } }, 25 }, "conflicting-readback", "a second readback of one source differs in view or branch scope from the first" },
			{ { { { "RG" } }, 26 }, "bindless-without-set", "a pass uses a bindless binding but declares no read of an image resource set" },
		};

		consteval ref<const diag::DiagnosticCodeInfo> rg(const StringView key_) {
			return diag::findCode(table, key_);
		}
	}

	[[nodiscard]] diag::Location locate(ref<const std::source_location> where_);

	/**/

	struct PassHandle {
		u32 index;

		[[nodiscard]] bool operator==(ref<const PassHandle>) const noexcept = default;
	};

	/** Build through `slot()`: the name is non-owning. */
	struct SlotId {
		StringView name;

		[[nodiscard]] bool operator==(ref<const SlotId>) const noexcept = default;
	};

	/**
	 * Interns the name, so the returned id stays valid after the caller's characters are gone.
	 */
	[[nodiscard]] SlotId slot(const StringView name_);

	using EffectRef = smr<const accel::AccelerationEffect>;

	enum class QueueHint : u8 {
		eGraphics,
		eCompute,
		eTransfer
	};

	/**
	 * Type-erased pass body; the core stays device-free, so the body type is only constructed through its factory.
	 */
	using ErasedBody = uptr<void, void (*)(ptr<void>)>;
	using BodyFactory = std::function<ErasedBody()>;

	/** Defined by the device layer; the erased pointer of a derived body points at this base. */
	class PassBody;

	/** A body type that does not derive `PassBody` has nothing to execute: the erased body is null. */
	template <class Body_, class... Args_>
	[[nodiscard]] ErasedBody makeBody(Args_&&... args_) {
		if constexpr (std::derived_from<Body_, PassBody>) {
			return ErasedBody { static_cast<ptr<PassBody>>(new Body_ { std::forward<Args_>(args_)... }), [](ptr<void> body_) { delete static_cast<ptr<PassBody>>(body_); } };

		} else {
			return ErasedBody { nullptr, nullptr };
		}
	}

	/** One branch of a switch or diverge. */
	struct BranchRef {
		u32 branching;
		u32 branch;
	};

	struct DeclaredResource {
		String name;
		ResourceDesc desc;
		Lifetime lifetime;
		Unwritten unwritten;
		Opt<RestingState> resting;
		Opt<BranchRef> scope;
		/* number of writes declared so far, the latest version */
		u32 versions;
		std::source_location where;
	};

	/** Version `n == 0` is the content at frame start: last frame's final version for history resources. */
	struct DeclaredAccess {
		ResourceView view;
		Version version;
		AccessFlags access;
		std::source_location where;
		/* set by reads(Version): the state after one exact write, never renumbered */
		bool pinned = false;
	};

	struct DeclaredBind {
		String id;
		ResourceView view;
		std::source_location where;
	};

	enum class Placement : u8 {
		eIn,
		eBefore,
		eAfter
	};

	/** A graph entry `bind()` resolved; the executor pre-fills it before the body runs. */
	struct ResolvedBind {
		String id;
		ResourceView view;
	};

	struct DeclaredPlacement {
		SlotId slot {};
		Placement placement {};
		std::source_location where;
	};

	struct DeclaredPass {
		String name;
		BodyFactory body;
		PassKind kind;
		EffectRef effect;
		Vector<DeclaredAccess> reads;
		Vector<DeclaredAccess> writes;
		Vector<DeclaredBind> binds;
		/** Ids the body binds itself; the contract treats them as filled outside the graph. */
		Vector<String> provided;
		Vector<ResolvedBind> resolved;
		RunPolicy runs;
		Opt<ResourceHandle> trigger;
		QueueHint queue;
		Vector<DeclaredPlacement> placements;
		Opt<BranchRef> scope;

		/** Fixed view mask; 0 = none. Exclusive with `maxViews`. */
		u32 views = 0uL;

		/** Record-time view mask bound by the body; 0 = the fixed form. */
		u32 maxViews = 0uL;

		accel::RasterState raster {};

		std::source_location where;
	};

	/** A switch (one branch runs) or a diverge (all branches run, unordered). */
	struct DeclaredBranching {
		String name;
		bool diverge;
		u32 branches;
		Opt<BranchRef> scope;
		std::source_location where;
	};

	struct DeclaredHostTask {
		String name;
		Vector<ResourceHandle> writes;
		std::source_location where;
	};

	struct ReadbackHandle {
		u32 index;

		[[nodiscard]] bool operator==(ref<const ReadbackHandle>) const noexcept = default;
	};

	/** `name` is the source resource's declared name, `pass` indexes `Declaration::passes`. */
	struct DeclaredReadback {
		String name;
		ResourceView source;
		ResourceHandle target;
		PassHandle pass;
		std::source_location where;
	};

	struct DeclaredContribution {
		SlotId slot {};
		ResourceHandle resource {};
		std::source_location where;
	};

	/**
	 * Plain data a block declares into; read edges are the versions each access records.
	 */
	struct Declaration {
		Vector<FeatureId> provides;
		Vector<FeatureId> requires_;
		Vector<DeclaredResource> resources;
		Vector<DeclaredPass> passes;
		Vector<DeclaredBranching> branchings;
		Vector<DeclaredHostTask> hostTasks;
		Vector<DeclaredContribution> contributions;
		Vector<DeclaredReadback> readbacks;
		Vector<diag::Diagnostic> diagnostics;
		/** The settings' present bit: the target rests in `ePresentSrcKHR` instead of shader-read; set by `expand`, read through `BlockBuilder::presentsTarget`. */
		bool presentTarget = false;
	};
}
