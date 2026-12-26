#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Reflect;
import Engine.Reflow;
#endif

namespace hg::editor::ui::service {
	/* Same actor and component; the location is left out, it changes when the actor moves to another domain. */
	[[nodiscard]] bool sameSubject(ref<const engine::acs::ComponentKey> left_, ref<const engine::acs::ComponentKey> right_) noexcept;

	/* invalidSerial = the actor itself; a default key = nothing. */
	[[nodiscard]] engine::acs::ComponentKey keyOf(nmpt<const Actor> actor_);

	[[nodiscard]] engine::acs::ComponentKey keyOf(nmpt<const HierarchyComponent> component_);

	/* The actor of an actor key; nullptr for a component key and once the actor is gone. */
	[[nodiscard]] ptr<Actor> resolveActor(ref<const engine::acs::ComponentKey> key_);

	class PropertyTarget {
	public:
		explicit PropertyTarget(engine::reflow::Source<engine::acs::ComponentKey> key_);

	private:
		engine::reflow::Source<engine::acs::ComponentKey> _key;

	public:
		/* Every edit of a section goes through here. madeFor_ is the subject the user saw; false, and no write, if it is gone or no longer the target. */
		template <class Subject_, class Fn_>
		bool edit(ref<const engine::acs::ComponentKey> madeFor_, Fn_&& write_) const {
			if (not sameSubject(madeFor_, key())) {
				return false;
			}

			auto* const subject = resolve<Subject_>();
			if (subject == nullptr) {
				return false;
			}

			std::invoke(write_, *subject);
			return true;
		}

		[[nodiscard]] engine::acs::ComponentKey key() const;

		/* The subject, Actor or a component type; nullptr when it is gone or of another type. */
		template <class Subject_>
		[[nodiscard]] ptr<Subject_> resolve() const {
			if constexpr (std::same_as<Subject_, Actor>) {
				return resolveActor();

			} else {
				return static_cast<ptr<Subject_>>(resolveComponent(typename ::hg::refl::query_type_id<Subject_>::result {}()));
			}
		}

		/* read_(ref<const Subject_>) -> T_ or Opt<T_>; no value without a subject. A new key is read at the next tick. */
		template <class Subject_, class Fn_>
		[[nodiscard]] auto read(Fn_ read_) const {
			using result_type = std::remove_cvref_t<std::invoke_result_t<Fn_&, ref<const Subject_>>>;
			using value_type = engine::reflow::PollValueType<void, ptr<result_type()>>;

			return engine::reflow::poll(
				[target = *this, reader = std::move(read_)]() mutable -> Opt<value_type> {
					auto* const subject = target.template resolve<Subject_>();
					if (subject == nullptr) {
						return None;
					}

					return std::invoke(reader, std::as_const(*subject));
				}
			) | engine::reflow::combine(_key, [](ref<const value_type> value_, ref<const engine::acs::ComponentKey>) { return value_; });
		}

	private:
		[[nodiscard]] ptr<Actor> resolveActor() const;

		[[nodiscard]] ptr<LogicComponent> resolveComponent(const type_id type_) const;
	};
}
