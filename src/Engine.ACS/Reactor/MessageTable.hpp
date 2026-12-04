#pragma once

#include <string.h>

#include "Record.hpp"
#include "../Archetype/LayoutInfo.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
#endif

namespace hg {
	class LogicComponent;
}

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

	/**
	 * Keeps the whole record whose KeyMember_ is largest (smallest), ties by the sender's (source uid, counter), then record bytes (D7).
	 * V_ is the record type, KeyMember_ a member of V_. The stored partial value is the record, padded to 8 bytes, plus u64 source and u32 counter.
	 */
	template <auto KeyMember_>
	struct MaxBy {};

	template <auto KeyMember_>
	struct MinBy {};

	/** The component's type is erased here: the cast to C_ happens only inside the thunks of the template that knows C_. */
	using DowncastFn = ptr<void> (*)(ptr<LogicComponent>);

	namespace detail {
		template <typename>
		struct ByOp {
			constexpr static bool value = false;
			constexpr static bool max = false;
		};

		template <auto K_>
		struct ByOp<MaxBy<K_>> {
			constexpr static bool value = true;
			constexpr static bool max = true;
			constexpr static auto key = K_;
		};

		template <auto K_>
		struct ByOp<MinBy<K_>> {
			constexpr static bool value = true;
			constexpr static bool max = false;
			constexpr static auto key = K_;
		};

		/** The component has its own metaclass (InheritMeta<C_, X>); else getMetaClass() reports a base and the exact walk never matches. */
		template <typename C_>
		concept OwnsMetaClass = std::is_same_v<
			std::remove_cvref_t<decltype(*std::declval<const C_&>().getMetaClass())>,
			typename C_::template meta_class<C_>
		>;

		template <typename C_>
		[[nodiscard]] constexpr type_id componentTypeOf() noexcept {
			if constexpr (std::is_base_of_v<LogicComponent, C_>) {
				static_assert(OwnsMetaClass<C_>, "component types must declare their metaclass via InheritMeta<C_, Base>");
				return refl::TypeId<C_>();

			} else {
				return type_id {};
			}
		}

		template <typename C_>
		[[nodiscard]] constexpr DowncastFn downcastOf() noexcept {
			if constexpr (std::is_base_of_v<LogicComponent, C_>) {
				return [](const ptr<LogicComponent> component_) -> ptr<void> { return static_cast<ptr<C_>>(component_); };

			} else {
				return nullptr;
			}
		}

		/** Size of the stored partial of a by-operation: the record rounded to 8, then source (u64) and counter (u32, padded). */
		[[nodiscard]] constexpr u32 byPartialSize(const u32 recordSize_) noexcept {
			return align_up(recordSize_, 8u) + 16u;
		}
	}

	enum class MessageError : u8 {
		eDuplicate,
		eOperationConflict,
		eTableFull
	};

	/** component_ is a C_ erased to ptr<void>; cast to C_ happens only inside the MessageTable thunks of the template that knows C_. */
	using ApplyFn = void (*)(ptr<void> component_, ptr<const std::byte> payload_);
	using CombineFn = void (*)(ptr<std::byte> into_, ptr<const std::byte> from_);

	struct MessageInfo {
		MessageKind kind;
		/** The tag ActorClass::entryTypes() uses. */
		ComponentTag component;
		/** refl::TypeId<C>(); type_id {} if C is not a LogicComponent (plain test structs). */
		type_id componentType;
		/** static_cast<C*>; nullptr if C does not derive LogicComponent. */
		DowncastFn downcast;
		u16 payloadSize;
		u16 payloadAlign;
		/** eApplied: calls the method; eAccumulator: folds a combined value into the field. */
		ApplyFn apply;
		/** eAccumulator only. */
		CombineFn combine;
		AccumulatorOp op;
		/** eAccumulator: tag of Op_; operation identity (MaxBy<&A::x> differs from MaxBy<&A::y>). */
		OpTag opTag {};
		/** eAccumulator: size of the value combine and apply take; payloadSize unless the operation stamps the sender. */
		u16 partialSize = 0u;
	};

	/**
	 * Methods and fields: the component tag plus the member pointer's bytes in a zeroed array.
	 * Consumed messages: the message tag and zero bytes. The other tag stays empty.
	 */
	struct MemberKey {
	public:
		[[nodiscard]] bool operator==(const MemberKey&) const noexcept = default;

	public:
		ComponentTag component {};
		MessageTag message {};
		Array<std::byte, 24> bytes {};
	};

	struct MemberKeyHash {
	public:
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
			key.message = MessageTag::of<M_>();
			return add(
				key,
				MessageInfo {
					.kind = MessageKind::eConsumed,
					.component = ComponentTag::of<typename M_::component_type>(),
					.componentType = detail::componentTypeOf<typename M_::component_type>(),
					.downcast = detail::downcastOf<typename M_::component_type>(),
					.payloadSize = static_cast<u16>(sizeof(M_)),
					.payloadAlign = static_cast<u16>(alignof(M_)),
					.apply = nullptr,
					.combine = nullptr,
					.op = AccumulatorOp::eSum
				}
			);
		}

		/**
		 * The field is a template argument because the fold and combine thunks carry no state.
		 * Sum needs `V_ += V_`; Min and Max need an arithmetic V_. A second operation on one field is eOperationConflict.
		 */
		template <auto Field_, typename Op_ = Sum>
		Result<MessageId, MessageError> registerAccumulator() {
			return registerAccumulatorImpl<Field_, Op_>(Field_);
		}

	public:
		/** The key find() looks a member up by; lets a declaration store the member until the table is complete. */
		template <typename C_, typename... Args_>
		[[nodiscard]] static MemberKey keyOf(void (C_::* const method_)(Args_...)) noexcept {
			return memberKey(method_);
		}

		template <typename C_, typename V_>
		[[nodiscard]] static MemberKey keyOf(V_ C_::* const field_) noexcept {
			return fieldKey(field_);
		}

	public:
		template <typename C_, typename... Args_>
		[[nodiscard]] Opt<MessageId> find(void (C_::* const method_)(Args_...)) const noexcept {
			return lookup(memberKey(method_));
		}

		template <typename C_, typename V_> requires (std::is_object_v<V_>)
		[[nodiscard]] Opt<MessageId> find(V_ C_::* const field_) const noexcept {
			return lookup(fieldKey(field_));
		}

		template <typename M_>
		[[nodiscard]] Opt<MessageId> find() const noexcept {
			auto key = MemberKey {};
			key.message = MessageTag::of<M_>();
			return lookup(key);
		}

		[[nodiscard]] Opt<MessageId> find(ref<const MemberKey> key_) const noexcept {
			return lookup(key_);
		}

		/**
		 * The reference is valid while no registration happens (D4: all registration precedes any send).
		 */
		[[nodiscard]] ref<const MessageInfo> info(const MessageId id_) const noexcept;

		[[nodiscard]] u32 size() const noexcept;

	private:
		Vector<MessageInfo> _infos;
		DenseMap<MemberKey, MessageId, MemberKeyHash> _ids;

	private:
		Result<MessageId, MessageError> add(ref<const MemberKey> key_, ref<const MessageInfo> info_);

		[[nodiscard]] Opt<MessageId> lookup(ref<const MemberKey> key_) const noexcept;

		template <typename C_, typename... Args_>
		[[nodiscard]] static MemberKey memberKey(void (C_::* const method_)(Args_...)) noexcept {
			static_assert(sizeof(method_) <= 24uLL, "Member pointer too large.");
			static_assert(
				std::has_unique_object_representations_v<decltype(method_)>,
				"Padded member-pointer models (multiple/virtual inheritance) are not supported as reactor methods."
			);
			auto key = MemberKey {};
			key.component = ComponentTag::of<C_>();
			std::memcpy(key.bytes.data(), std::addressof(method_), sizeof(method_));
			return key;
		}

		/** Marker in the last byte keeps a field key apart from a method key. */
		template <typename C_, typename V_>
		[[nodiscard]] static MemberKey fieldKey(V_ C_::* const field_) noexcept {
			static_assert(sizeof(field_) < 24uLL, "Member pointer too large.");
			static_assert(
				std::has_unique_object_representations_v<decltype(field_)>,
				"Padded member-pointer models are not supported as accumulator fields."
			);
			auto key = MemberKey {};
			key.component = ComponentTag::of<C_>();
			std::memcpy(key.bytes.data(), std::addressof(field_), sizeof(field_));
			key.bytes[23] = std::byte { 1u };
			return key;
		}

		template <typename Op_, typename V_>
		static void accumulate(ref<V_> into_, ref<const V_> value_) noexcept {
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
			constexpr auto by = detail::ByOp<Op_>::value;
			static_assert(not by || sizeof(V_) <= 0xffffuLL - 23uLL, "Payload above 65'535 bytes.");
			constexpr auto op = by ? (detail::ByOp<Op_>::max ? AccumulatorOp::eMaxBy : AccumulatorOp::eMinBy) :
				std::is_same_v<Op_, Sum> ? AccumulatorOp::eSum :
				std::is_same_v<Op_, Min> ? AccumulatorOp::eMin : AccumulatorOp::eMax;
			constexpr auto opTag = OpTag::of<Op_>();

			const auto key = fieldKey(Field_);
			if (const auto existing = lookup(key)) {
				return Result<MessageId, MessageError>::unexpected(
					info(*existing).opTag == opTag ? MessageError::eDuplicate : MessageError::eOperationConflict
				);
			}

			auto apply = ApplyFn {};
			auto combine = CombineFn {};
			if constexpr (by) {
				apply = [](const ptr<void> component_, const ptr<const std::byte> payload_) {
					constexpr auto keyOf = detail::ByOp<Op_>::key;
					auto& field = static_cast<ptr<C_>>(component_)->*Field_;
					const auto incoming = load<V_>(payload_);
					// The field has no sender: only the key is compared and the field stays on a tie.
					if (detail::ByOp<Op_>::max ? field.*keyOf < incoming.*keyOf : incoming.*keyOf < field.*keyOf) {
						field = incoming;
					}
				};
				combine = [](const ptr<std::byte> into_, const ptr<const std::byte> from_) {
					const auto c = comparePartial<Op_, V_>(from_, into_);
					if (detail::ByOp<Op_>::max ? c > 0 : c < 0) {
						std::memcpy(into_, from_, detail::byPartialSize(sizeof(V_)));
					}
				};

			} else {
				apply = [](const ptr<void> component_, const ptr<const std::byte> payload_) {
					accumulate<Op_>(static_cast<ptr<C_>>(component_)->*Field_, load<V_>(payload_));
				};
				combine = [](const ptr<std::byte> into_, const ptr<const std::byte> from_) {
					auto value = load<V_>(into_);
					accumulate<Op_>(value, load<V_>(from_));
					std::memcpy(into_, std::addressof(value), sizeof(V_));
				};
			}

			return add(
				key,
				MessageInfo {
					.kind = MessageKind::eAccumulator,
					.component = ComponentTag::of<C_>(),
					.componentType = detail::componentTypeOf<C_>(),
					.downcast = detail::downcastOf<C_>(),
					.payloadSize = static_cast<u16>(sizeof(V_)),
					.payloadAlign = static_cast<u16>(alignof(V_)),
					.apply = apply,
					.combine = combine,
					.op = op,
					.opTag = opTag,
					.partialSize = static_cast<u16>(by ? detail::byPartialSize(sizeof(V_)) : sizeof(V_))
				}
			);
		}

		/** Three-way over (key, source, counter, record bytes) of two stored partials: record, then u64 source, then u32 counter. */
		template <typename Op_, typename V_>
		[[nodiscard]] static int comparePartial(const ptr<const std::byte> a_, const ptr<const std::byte> b_) noexcept {
			constexpr auto size = detail::byPartialSize(sizeof(V_));
			const auto a = load<V_>(a_);
			const auto b = load<V_>(b_);
			const auto ka = a.*detail::ByOp<Op_>::key;
			const auto kb = b.*detail::ByOp<Op_>::key;
			if (ka != kb) {
				return ka < kb ? -1 : 1;
			}

			const auto sa = load<u64>(a_ + size - 16uz);
			const auto sb = load<u64>(b_ + size - 16uz);
			if (sa != sb) {
				return sa < sb ? -1 : 1;
			}

			const auto ca = load<u32>(a_ + size - 8uz);
			const auto cb = load<u32>(b_ + size - 8uz);
			if (ca != cb) {
				return ca < cb ? -1 : 1;
			}

			return std::memcmp(a_, b_, sizeof(V_));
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
					.component = ComponentTag::of<C_>(),
					.componentType = detail::componentTypeOf<C_>(),
					.downcast = detail::downcastOf<C_>(),
					.payloadSize = static_cast<u16>(layout.size),
					.payloadAlign = static_cast<u16>(layout.align),
					.apply = [](const ptr<void> component_, const ptr<const std::byte> payload_) {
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
		[[nodiscard]] static Arg_ load(const ptr<const std::byte> from_) noexcept {
			auto value = Arg_ {};
			std::memcpy(std::addressof(value), from_, sizeof(Arg_));
			return value;
		}
	};
}
