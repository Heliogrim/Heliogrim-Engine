#pragma once

#include <span>
#include <thread>

#include "Accumulator.hpp"
#include "Apply.hpp"
#include "MessageTable.hpp"
#include "Record.hpp"
#include "Target.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	struct SendCounters {
		/** Unregistered method, field or message, or an accumulate with the wrong operation. */
		u64 unregistered = 0u;
	};

	/**
	 * Installs itself for the calling thread; restores the previous scope on destruction. The source is the sending actor's key (D7).
	 * shortcut: the send scope is thread-local, a tick that yields must not send; move the scope pointer onto the fiber when ticks are mounted (stage plan).
	 */
	class SendScope {
	public:
		SendScope(
			ref<const MessageTable> table_,
			ref<SendShard> shard_,
			const Target source_,
			ref<SendCounters> counters_
		) noexcept;

		SendScope(const SendScope&) = delete;

		SendScope& operator=(const SendScope&) = delete;

		~SendScope();

		/** Leading key of [10] for the sends that follow. */
		void setKey(const u64 key_) noexcept;

		/** nullptr if the calling thread has no open scope. */
		[[nodiscard]] static ptr<SendScope> current() noexcept;

		/** Process-wide count of sends without an open scope (release builds; dev builds assert). */
		[[nodiscard]] static u64 noScopeSends() noexcept;

		static void countNoScope() noexcept;

		[[nodiscard]] ref<const MessageTable> table() const noexcept {
			return *_table;
		}

		[[nodiscard]] ref<SendShard> shard() const noexcept {
			return *_shard;
		}

		[[nodiscard]] ref<SendCounters> counters() const noexcept {
			return *_counters;
		}

		[[nodiscard]] ref<Sender> sender() noexcept {
			return _sender;
		}

		/** assertd: a scope used from another thread than it was opened on. */
		void checkThread() const noexcept;

	private:
		ptr<const MessageTable> _table;
		ptr<SendShard> _shard;
		ptr<SendCounters> _counters;
		Sender _sender;
		ptr<SendScope> _previous;
		std::thread::id _thread;
	};

	namespace detail {
		/** The scope to send through, or nullptr after counting the miss. */
		[[nodiscard]] inline ptr<SendScope> sendScopeOrCount() noexcept {
			const auto scope = SendScope::current();
			if (scope == nullptr) {
				::hg::assertd(false);
				SendScope::countNoScope();
				return nullptr;
			}
			scope->checkThread();
			return scope;
		}
	}

	template <typename C_, typename... Args_, typename... Given_>
	void Target::send(void (C_::*method_)(Args_...), Given_&&... args_) const {
		static_assert(sizeof...(Args_) == sizeof...(Given_), "Argument count does not match the method.");

		const auto scope = detail::sendScopeOrCount();
		if (scope == nullptr) {
			return;
		}

		const auto id = scope->table().find(method_);
		if (not id.has_value()) {
			::hg::assertd(false);
			++scope->counters().unregistered;
			return;
		}

		constexpr auto layout = payloadLayout<Args_...>();
		auto slot = std::array<std::byte, layout.size> {};
		packMethodPayload(method_, std::span<std::byte> { slot }, std::forward<Given_>(args_)...);
		scope->shard().records.write(scope->sender(), *this, *id, slot);
	}

	template <typename M_>
	void Target::send(ref<const M_> message_) const {
		static_assert(std::is_trivially_copyable_v<M_>, "Consumed messages are copied byte-wise [30].");

		const auto scope = detail::sendScopeOrCount();
		if (scope == nullptr) {
			return;
		}

		const auto id = scope->table().template find<M_>();
		if (not id.has_value()) {
			::hg::assertd(false);
			++scope->counters().unregistered;
			return;
		}

		scope->shard().records.write(scope->sender(), *this, *id, std::as_bytes(std::span<const M_, 1> { &message_, 1uz }));
	}

	template <typename Op_, typename C_, typename V_>
	void Target::accumulate(V_ C_::* field_, std::type_identity_t<V_> value_) const {
		const auto scope = detail::sendScopeOrCount();
		if (scope == nullptr) {
			return;
		}

		const auto id = scope->table().find(field_);
		if (not id.has_value() || scope->table().info(*id).opTag != std::addressof(detail::type_tag<Op_>)) {
			::hg::assertd(false);
			++scope->counters().unregistered;
			return;
		}

		scope->shard().accumulators.add(
			scope->sender(),
			*this,
			*id,
			std::as_bytes(std::span<const V_, 1> { &value_, 1uz })
		);
	}

	template <typename C_, typename... Args_>
	bool Target::answers(void (C_::*)(Args_...), ref<const Registry> registry_) const {
		auto info = MessageInfo {};
		info.component = std::addressof(detail::type_tag<C_>);
		info.componentType = detail::componentTypeOf<C_>();
		info.downcast = detail::downcastOf<C_>();
		return resolveTarget(registry_, *this, info, 0u).component != nullptr;
	}
}
