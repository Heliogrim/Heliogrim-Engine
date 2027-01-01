#pragma once

#include "PropertySubject.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Reflect;
import Engine.Reflow;
import std;
#endif

namespace hg::editor::ui::service {
	class PropertyTarget {
	public:
		/* Writes a field back to its default, true if it wrote. A captured target would be a cycle. */
		using reset_fn = std::function<bool(ref<const PropertyTarget>)>;

	public:
		explicit PropertyTarget(engine::reflow::Source<engine::acs::ComponentKey> key_);

	private:
		engine::reflow::Source<engine::acs::ComponentKey> _key;
		/* Shared by the copies, a target is copied into its reads. */
		sptr<Vector<reset_fn>> _resets;

	public:
		void addReset(reset_fn reset_);

		/* Returns the number of fields written. */
		/* Settle open edits first, else a later commit writes over the default. */
		u32 resetAll() const;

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

	public:
		[[nodiscard]] engine::acs::ComponentKey key() const;

	public:
		/* The subject, Actor or a component type; nullptr when it is gone or of another type. */
		template <class Subject_>
		[[nodiscard]] ptr<Subject_> resolve() const {
			if constexpr (std::same_as<Subject_, Actor>) {
				return resolveActor();

			} else {
				return static_cast<ptr<Subject_>>(resolveComponent(typename ::hg::refl::query_type_id<Subject_>::result {}()));
			}
		}

	private:
		[[nodiscard]] ptr<Actor> resolveActor() const;

		[[nodiscard]] ptr<LogicComponent> resolveComponent(const type_id type_) const;

	public:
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
	};
}
