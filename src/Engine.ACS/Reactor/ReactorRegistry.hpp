#pragma once

#include <deque>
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
			decl().require.push_back(detail::tag_of<Tag_>);
			return *this;
		}

		template <typename Tag_>
		ref<ReactorBuilder> exclude() {
			decl().exclude.push_back(detail::tag_of<Tag_>);
			return *this;
		}

		template <typename T_>
		ref<ReactorBuilder> wakeOn() {
			decl().wakeOn.push_back(detail::tag_of<T_>);
			return *this;
		}

		template <typename Fn_>
		ref<ReactorBuilder> before(const Fn_ other_) {
			// shortcut: keyed by function address; identical code folding can merge identical functions, upgrade to an explicit id then.
			decl().before.push_back(reinterpret_cast<ptr<const void>>(other_));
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
		ref<ReactorBuilder> emits(void (C_::*method_)(A_...)) {
			return emitsMember(MessageTable::keyOf(method_));
		}

		/** Accumulator field: only looked up, the operation is fixed at the field's own registration. */
		template <typename C_, typename V_>
		ref<ReactorBuilder> emits(V_ C_::* field_) {
			return emitsMember(MessageTable::keyOf(field_));
		}

		/** Marks the emit stated last [24]. */
		ref<ReactorBuilder> feedback();

		ref<ReactorBuilder> mount(ReactorStage stages_);

	private:
		ptr<ReactorRegistry> _registry;
		size_t _index;

		[[nodiscard]] ref<ReactorDecl> decl() const noexcept;

		ref<ReactorBuilder> emitsMember(const MemberKey& key_);

		ref<ReactorBuilder> emitsResolved(const MessageId message_);
	};

	class ReactorRegistry {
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
			decl.fn = reinterpret_cast<ptr<const void>>(fn_);
			decl.where = where_;
			decl.invoke = Signature::invoke;
			decl.params.assign(Signature::params.begin(), Signature::params.end());
			return _builders.emplace_back(*this, _decls.size() - 1uz);
		}

		/** Declares Tag_ a runtime flag [12]; any other require/exclude tag is a fixed tag of the shape. */
		template <typename Tag_>
		void flag() {
			_flags.push_back(detail::tag_of<Tag_>);
		}

		/** One entry of the project ordering asset. */
		void order(OrderPair pair_);

		[[nodiscard]] std::span<const ReactorDecl> decls() const noexcept;

		[[nodiscard]] std::span<const OrderPair> orderPairs() const noexcept;

		[[nodiscard]] std::span<const ptr<const void>> flags() const noexcept;

		[[nodiscard]] ref<const MessageTable> messages() const noexcept;

	private:
		friend class ReactorBuilder;

		ptr<MessageTable> _messages;
		Vector<ReactorDecl> _decls;
		/** A deque: references to elements survive growth. */
		std::deque<ReactorBuilder> _builders;
		Vector<OrderPair> _order;
		Vector<ptr<const void>> _flags;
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
