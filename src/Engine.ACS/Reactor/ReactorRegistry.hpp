#pragma once

#include <source_location>
#include <span>

#include "ReactorDecl.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	class ReactorRegistry;

	/** Setters only store; every check is in the build pass. Holds registry and index, so it survives growth of the declarations. */
	class ReactorBuilder {
	public:
		ReactorBuilder(ref<ReactorRegistry> registry_, const size_t index_) noexcept;

	public:
		template <typename Tag_>
		ref<ReactorBuilder> require() {
			decl().require.push_back(GateTag::of<Tag_>());
			return *this;
		}

		template <typename Tag_>
		ref<ReactorBuilder> exclude() {
			decl().exclude.push_back(GateTag::of<Tag_>());
			return *this;
		}

		template <typename T_>
		ref<ReactorBuilder> wakeOn() {
			decl().wakeOn.push_back(ComponentTag::of<T_>());
			return *this;
		}

		template <typename Fn_>
		ref<ReactorBuilder> before(const Fn_ other_) {
			// shortcut: keyed by function address; identical code folding can merge identical functions, upgrade to an explicit id then.
			decl().before.push_back(ReactorFn::of(other_));
			return *this;
		}

		ref<ReactorBuilder> maxDt(const f32 seconds_);

		/** Consumed message; registered here if absent. */
		template <typename M_>
		ref<ReactorBuilder> emits();

		/**
		 * Applied method. The table cannot register a runtime member pointer, so an unregistered method is stored
		 * as its member key and resolved by the build pass.
		 */
		template <typename C_, typename... A_>
		ref<ReactorBuilder> emits(void (C_::* const method_)(A_...)) {
			return emitsMember(MessageTable::keyOf(method_));
		}

		/** Accumulator field: only looked up, the operation is fixed at the field's own registration. */
		template <typename C_, typename V_>
		ref<ReactorBuilder> emits(V_ C_::* const field_) {
			return emitsMember(MessageTable::keyOf(field_));
		}

		/** Marks the emit stated last [24]. */
		ref<ReactorBuilder> feedback();

		ref<ReactorBuilder> mount(const ReactorStage stages_);

	private:
		ptr<ReactorRegistry> _registry;
		size_t _index;

	private:
		[[nodiscard]] ref<ReactorDecl> decl() const noexcept;

		ref<ReactorBuilder> emitsMember(ref<const MemberKey> key_);

		ref<ReactorBuilder> emitsResolved(const MessageId message_);
	};

	class ReactorRegistry {
	private:
		friend class ReactorBuilder;

	public:
		explicit ReactorRegistry(ref<MessageTable> messages_);

		/** Builders point at the registry. */
		ReactorRegistry(const ReactorRegistry&) = delete;
		ReactorRegistry& operator=(const ReactorRegistry&) = delete;

	public:
		/** The returned builder stays valid for the life of the registry. */
		template <typename Fn_>
		ref<ReactorBuilder> registerReactor(const Fn_ fn_, const std::source_location where_ = std::source_location::current()) {
			using Signature = ReactorSignature<Fn_>;
			auto& decl = _decls.emplace_back();
			// shortcut: keyed by function address; identical code folding can merge identical functions, upgrade to an explicit id then.
			decl.fn = ReactorFn::of(fn_);
			decl.where = where_;
			decl.invoke = Signature::invoke;
			decl.params.assign(Signature::params.begin(), Signature::params.end());
			return _builders.emplace_back(*this, _decls.size() - 1uz);
		}

		/** Declares Tag_ a runtime flag [12]; any other require/exclude tag is a fixed tag of the shape. */
		template <typename Tag_>
		void flag() {
			_flags.push_back(FlagTag::of<Tag_>());
		}

		/** One entry of the project ordering asset. */
		void order(const OrderPair pair_);

		[[nodiscard]] std::span<const ReactorDecl> decls() const noexcept;

		[[nodiscard]] std::span<const OrderPair> orderPairs() const noexcept;

		[[nodiscard]] std::span<const FlagTag> flags() const noexcept;

		[[nodiscard]] ref<const MessageTable> messages() const noexcept;

	private:
		ptr<MessageTable> _messages;
		Vector<ReactorDecl> _decls;
		/** A deque: references to elements survive growth. */
		Deque<ReactorBuilder> _builders;
		Vector<OrderPair> _order;
		Vector<FlagTag> _flags;
	};

	template <typename M_>
	ref<ReactorBuilder> ReactorBuilder::emits() {
		auto id = _registry->_messages->template find<M_>();
		if (not id) {
			// Cannot fail: find ran first, and eTableFull only comes past the last id below unresolvedMessage.
			id = _registry->_messages->template registerConsumed<M_>().value();
		}
		return emitsResolved(*id);
	}
}
