#pragma once

#include <array>
#include <cstring>
#include <tuple>

#include "Record.hpp"
#include "../Archetype/LayoutInfo.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	enum class MessageKind : u8 {
		eApplied,
		eConsumed,
		eAccumulator
	};

	enum class AccumulatorOp : u8 {
		eSum,
		eMin,
		eMax,
		eMaxBy,
		eMinBy
	};

	/**
	 * Sum of floats compiles and is NOT sorted: float addition is not associative, so the result depends on the shard split.
	 * Use integers or fixed point where the result must be reproducible. Signed-integer overflow is undefined behavior.
	 */
	struct Sum {};

	/** Min/Max of floats: NaN and -0/+0 make the result depend on the shard split, as for Sum. Warned, not enforced. */
	struct Min {};

	struct Max {};

	enum class MessageError : u8 {
		eDuplicate,
		eOperationConflict,
		eTableFull
	};

	using ApplyFn = void (*)(ptr<void> component_, ptr<const std::byte> payload_);
	using CombineFn = void (*)(ptr<std::byte> into_, ptr<const std::byte> from_);

	struct MessageInfo {
		MessageKind kind;
		/** &detail::type_tag<C>, the tag ActorClass::entryTypes() uses. */
		ptr<const void> component;
		// Task 11 adds `type_id componentType` and `downcast` for the registry resolver
		u16 payloadSize;
		u16 payloadAlign;
		/** eApplied: calls the method; eAccumulator: folds a combined value into the field. */
		ApplyFn apply;
		/** eAccumulator only. */
		CombineFn combine;
		AccumulatorOp op;
	};

	/**
	 * The component tag plus the member pointer's bytes in a zeroed array; consumed messages use their own type tag and zero bytes.
	 */
	struct MemberKey {
		ptr<const void> tag = nullptr;
		std::array<std::byte, 24> bytes {};

		[[nodiscard]] bool operator==(const MemberKey&) const noexcept = default;
	};

	struct MemberKeyHash {
		[[nodiscard]] u64 operator()(const MemberKey& key_) const noexcept;
	};

	/**
	 * Ids are given in registration order, which is stable within one binary only. Registration is single-threaded
	 * and in a fixed program order, because the id is a sort key (D4). Applied methods must be registered before they are sent.
	 * shortcut: fields in one union share an offset and collide (the second registration is eDuplicate or eOperationConflict).
	 * shortcut: methods are keyed by address; ICF-folded identical methods collide, upgrade to a per-method tag if a case appears
	 * (the second registration then returns eDuplicate in release only).
	 */
	class MessageTable {
	public:
		/**
		 * The method is a template argument because ApplyFn carries no state: a runtime member pointer cannot be turned into a thunk.
		 * An applied method must not be virtual (a pointer to a virtual member is a thunk address).
		 * D3: `&D::inheritedMethod` has type `B::*`, so the registration (and the lookup) is keyed by B, not D.
		 */
		template <auto Method_>
		Result<MessageId, MessageError> registerApplied() {
			return registerAppliedImpl<Method_>(Method_);
		}

		/**
		 * M_ derives from Message<C> (Task 12 adds the base; here any trivially copyable struct with M_::component_type).
		 */
		template <typename M_>
		Result<MessageId, MessageError> registerConsumed() {
			static_assert(std::is_trivially_copyable_v<M_>, "Consumed messages are copied byte-wise [30].");
			static_assert(sizeof(M_) <= 0xffffuLL, "Payload above 65'535 bytes.");
			static_assert(alignof(M_) <= 8uLL, "Records are 8-byte aligned.");

			auto key = MemberKey {};
			key.tag = std::addressof(detail::type_tag<M_>);
			return add(
				key,
				MessageInfo {
					.kind = MessageKind::eConsumed,
					.component = std::addressof(detail::type_tag<typename M_::component_type>),
					.payloadSize = static_cast<u16>(sizeof(M_)),
					.payloadAlign = static_cast<u16>(alignof(M_)),
					.apply = nullptr,
					.combine = nullptr,
					.op = AccumulatorOp::eSum
				}
			);
		}

		template <typename C_, typename... Args_>
		[[nodiscard]] Opt<MessageId> find(void (C_::*method_)(Args_...)) const noexcept {
			return lookup(memberKey(method_));
		}

		/**
		 * The field is a template argument because the fold and combine thunks carry no state.
		 * Sum needs `V_ += V_`; Min and Max need an arithmetic V_. A second operation on one field is eOperationConflict.
		 */
		template <auto Field_, typename Op_ = Sum>
		Result<MessageId, MessageError> registerAccumulator() {
			return registerAccumulatorImpl<Field_, Op_>(Field_);
		}

		template <typename C_, typename V_> requires (std::is_object_v<V_>)
		[[nodiscard]] Opt<MessageId> find(V_ C_::* field_) const noexcept {
			return lookup(fieldKey(field_));
		}

		template <typename M_>
		[[nodiscard]] Opt<MessageId> find() const noexcept {
			auto key = MemberKey {};
			key.tag = std::addressof(detail::type_tag<M_>);
			return lookup(key);
		}

		/**
		 * The reference is valid while no registration happens (D4: all registration precedes any send).
		 */
		[[nodiscard]] ref<const MessageInfo> info(MessageId id_) const noexcept;

		[[nodiscard]] u32 size() const noexcept;

	private:
		Vector<MessageInfo> _infos;
		DenseMap<MemberKey, MessageId, MemberKeyHash> _ids;

		Result<MessageId, MessageError> add(const MemberKey& key_, const MessageInfo& info_);

		[[nodiscard]] Opt<MessageId> lookup(const MemberKey& key_) const noexcept;

		template <typename C_, typename... Args_>
		[[nodiscard]] static MemberKey memberKey(void (C_::*method_)(Args_...)) noexcept {
			static_assert(sizeof(method_) <= 24uLL, "Member pointer too large.");
			static_assert(
				std::has_unique_object_representations_v<decltype(method_)>,
				"Padded member-pointer models (multiple/virtual inheritance) are not supported as reactor methods."
			);
			auto key = MemberKey {};
			key.tag = std::addressof(detail::type_tag<C_>);
			std::memcpy(key.bytes.data(), std::addressof(method_), sizeof(method_));
			return key;
		}

		/** Marker in the last byte keeps a field key apart from a method key. */
		template <typename C_, typename V_>
		[[nodiscard]] static MemberKey fieldKey(V_ C_::* field_) noexcept {
			static_assert(sizeof(field_) < 24uLL, "Member pointer too large.");
			static_assert(
				std::has_unique_object_representations_v<decltype(field_)>,
				"Padded member-pointer models are not supported as accumulator fields."
			);
			auto key = MemberKey {};
			key.tag = std::addressof(detail::type_tag<C_>);
			std::memcpy(key.bytes.data(), std::addressof(field_), sizeof(field_));
			key.bytes[23] = std::byte { 1u };
			return key;
		}

		template <typename Op_, typename V_>
		static void accumulate(V_& into_, const V_& value_) noexcept {
			if constexpr (std::is_same_v<Op_, Sum>) {
				into_ += value_;
			} else {
				static_assert(std::is_arithmetic_v<V_>, "Min and Max need an arithmetic field.");
				if constexpr (std::is_same_v<Op_, Min>) {
					into_ = value_ < into_ ? value_ : into_;
				} else {
					static_assert(std::is_same_v<Op_, Max>, "Unknown accumulator operation.");
					into_ = into_ < value_ ? value_ : into_;
				}
			}
		}

		template <auto Field_, typename Op_, typename C_, typename V_>
		Result<MessageId, MessageError> registerAccumulatorImpl(V_ C_::*) {
			static_assert(std::is_trivially_copyable_v<V_>, "Accumulated values are copied byte-wise [30].");
			static_assert(sizeof(V_) <= 0xffffuLL, "Payload above 65'535 bytes.");
			static_assert(alignof(V_) <= 8uLL, "Records are 8-byte aligned.");
			constexpr auto op = std::is_same_v<Op_, Sum> ? AccumulatorOp::eSum :
				std::is_same_v<Op_, Min> ? AccumulatorOp::eMin : AccumulatorOp::eMax;

			const auto key = fieldKey(Field_);
			if (const auto existing = lookup(key)) {
				return Result<MessageId, MessageError>::unexpected(
					info(*existing).op == op ? MessageError::eDuplicate : MessageError::eOperationConflict
				);
			}

			return add(
				key,
				MessageInfo {
					.kind = MessageKind::eAccumulator,
					.component = std::addressof(detail::type_tag<C_>),
					.payloadSize = static_cast<u16>(sizeof(V_)),
					.payloadAlign = static_cast<u16>(alignof(V_)),
					.apply = [](ptr<void> component_, ptr<const std::byte> payload_) {
						accumulate<Op_>(static_cast<ptr<C_>>(component_)->*Field_, load<V_>(payload_));
					},
					.combine = [](ptr<std::byte> into_, ptr<const std::byte> from_) {
						auto value = load<V_>(into_);
						accumulate<Op_>(value, load<V_>(from_));
						std::memcpy(into_, std::addressof(value), sizeof(V_));
					},
					.op = op
				}
			);
		}

		template <auto Method_, typename C_, typename... Args_>
		Result<MessageId, MessageError> registerAppliedImpl(void (C_::*)(Args_...)) {
			static_assert(
				(std::is_trivially_copyable_v<std::remove_cvref_t<Args_>> && ...),
				"Applied arguments are copied byte-wise [30]."
			);
			constexpr static auto layout = payloadLayout<Args_...>();
			static_assert(layout.size <= 0xffffu, "Payload above 65'535 bytes.");
			static_assert(layout.align <= 8u, "Records are 8-byte aligned.");

			return add(
				memberKey(Method_),
				MessageInfo {
					.kind = MessageKind::eApplied,
					.component = std::addressof(detail::type_tag<C_>),
					.payloadSize = static_cast<u16>(layout.size),
					.payloadAlign = static_cast<u16>(layout.align),
					.apply = [](ptr<void> component_, ptr<const std::byte> payload_) {
						[&]<std::size_t... Is_>(std::index_sequence<Is_...>) {
							(static_cast<ptr<C_>>(component_)->*Method_)(
								load<std::remove_cvref_t<Args_>>(payload_ + layout.offsets[Is_])...
							);
						}(std::index_sequence_for<Args_...> {});
					},
					.combine = nullptr,
					.op = AccumulatorOp::eSum
				}
			);
		}

		template <typename Arg_>
		[[nodiscard]] static Arg_ load(ptr<const std::byte> from_) noexcept {
			auto value = Arg_ {};
			std::memcpy(std::addressof(value), from_, sizeof(Arg_));
			return value;
		}
	};
}
