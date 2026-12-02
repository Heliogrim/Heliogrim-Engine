#pragma once

#include <source_location>

#include "MessageTable.hpp"
#include "ReactorSignature.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	enum class ReactorId : u16 {};

	enum class ReactorStage : u8 {
		ePrePhysics = 1,
		ePhysicsEvents = 2,
		ePostPhysics = 4,
		eAll = 7
	};

	/**
	 * message is resolved when the emit was stated by type or the member was registered already; otherwise
	 * member holds the key (tag != nullptr) and the build pass resolves it.
	 */
	struct EmitDecl {
		MessageId message;
		bool feedback;
		MemberKey member = {};
	};

	struct ReactorDecl {
		/** Identity of the reactor: the function's address. */
		ptr<const void> fn = nullptr;
		/** Names the reactor in errors. */
		std::source_location where;
		InvokeFn invoke = nullptr;
		Vector<ParamDecl> params;
		Vector<ptr<const void>> require;
		Vector<ptr<const void>> exclude;
		Vector<ptr<const void>> wakeOn;
		Vector<EmitDecl> emits;
		/** Fn addresses of the reactors this one precedes [15]. */
		Vector<ptr<const void>> before;
		/** feedback() was stated before any emit; the build pass reports it. */
		bool feedbackWithoutEmit = false;
		Opt<f32> maxDt;
		u8 mounts = static_cast<u8>(ReactorStage::eAll);
	};

	/** "first before second": one entry of the ordering asset [19]. */
	struct OrderPair {
		ptr<const void> first;
		ptr<const void> second;
	};
}
