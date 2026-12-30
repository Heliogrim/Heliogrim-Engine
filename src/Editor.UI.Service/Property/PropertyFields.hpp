#pragma once

#include "PropertyTarget.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui::service {
	/* The default is what the reader shows for a new component, an actor has none. */
	template <class Subject_, class Input_, class Read_>
	void setDefaultFrom(ref<Input_> input_, ref<Read_> read_) {
		if constexpr (not std::same_as<Subject_, Actor>) {
			/* Built per field, a static one would outlive the engine. */
			const auto fresh = Subject_ { ComponentGuid {}, CachedActorPointer {}, nullptr };
			input_.setDefaultValue(std::invoke(read_, fresh));
		}
	}

	/*
	 * write_(ref<Subject_>, value); the value type is the slot type of the input.
	 * A writer of a number field may take a third argument, true for a value which was set, not stepped or dragged.
	 */
	template <class Subject_, class Input_, class Read_, class Write_>
	void bindField(ref<Input_> input_, ref<const sptr<PropertyTarget>> target_, Read_ read_, Write_ write_) {
		/* Key of the last read, the subject the shown value belongs to: an edited field defers its read. */
		auto shown = make_sptr<engine::acs::ComponentKey>();
		setDefaultFrom<Subject_>(input_, read_);

		engine::reflow::bindSlot<engine::reflow::attr::InputData::value>(
			input_,
			target_->template read<Subject_>(
				[shown, target_, reader = std::move(read_)](ref<const Subject_> subject_) mutable -> decltype(auto) {
					*shown = target_->key();
					return std::invoke(reader, subject_);
				}
			)
		);

		/* The input owns the listener, so it is captured unowned. */
		::hg::discard = input_.onInputChange(
			[input = std::addressof(input_), target_, shown, writer = std::move(write_)](
				ref<const engine::reflow::InputChangeEvent> event_
			) mutable {
				::hg::discard = target_->template edit<Subject_>(
					*shown,
					[&](ref<Subject_> subject_) {
						if constexpr (std::is_invocable_v<Write_&, ref<Subject_>, decltype(input->value()), bool>) {
							// Steps and drags commit with a delta; one begun on uncommitted text stays a move
							const auto jump = event_.phase == engine::reflow::InputChangePhase::eCommit &&
								input->gestureDelta() == 0.;
							std::invoke(writer, subject_, input->value(), jump);

						} else {
							std::invoke(writer, subject_, input->value());
						}
					}
				);
				return engine::reflow::EventResponse::eConsumed;
			}
		);
	}

	/* Read only. */
	template <class Subject_, class Input_, class Read_>
	void bindField(ref<Input_> input_, ref<const sptr<PropertyTarget>> target_, Read_ read_) {
		setDefaultFrom<Subject_>(input_, read_);
		engine::reflow::bindSlot<engine::reflow::attr::InputData::value>(
			input_,
			target_->template read<Subject_>(std::move(read_))
		);
		input_.setReadOnly(true);
	}

	/*
	 * read_(ref<const Subject_>) -> dvec3 or Opt<dvec3>, writeAxis_(ref<Subject_>, u32 axis, f64).
	 * Writes only the axes which differ from the vector last read or written.
	 * writeAxis_ may take a fourth argument, as the third one of bindField.
	 */
	template <class Subject_, class Read_, class Write_>
	void bindVector(
		ref<engine::reflow::uikit::InputVec> input_,
		ref<const sptr<PropertyTarget>> target_,
		Read_ read_,
		Write_ writeAxis_
	) {
		struct Shown {
			engine::acs::ComponentKey key;
			engine::reflow::uikit::InputVec::value_type base;
		};

		auto shown = make_sptr<Shown>();
		setDefaultFrom<Subject_>(input_, read_);

		/* The input owns the binding and the listener, so it is captured unowned. */
		auto* const input = std::addressof(input_);
		engine::reflow::bindSlot<engine::reflow::attr::InputData::value>(
			input_,
			target_->template read<Subject_>(
				[input, shown, target_, reader = std::move(read_)](
					ref<const Subject_> subject_
				) mutable -> std::invoke_result_t<Read_&, ref<const Subject_>> {
					decltype(auto) next = std::invoke(reader, subject_);
					const auto key = target_->key();

					/*
					 * A scrub defers the slot, and open text belongs to the subject it was typed for:
					 * the base stays with what the input shows.
					 */
					if (not input->defersBinding(engine::reflow::attr::InputData::value) &&
						(not input->isEditing() || sameSubject(key, shown->key))) {
						shown->key = key;
						using vector_type = engine::reflow::uikit::InputVec::value_type;
						if constexpr (std::same_as<std::remove_cvref_t<decltype(next)>, vector_type>) {
							shown->base = next;

						} else if (next != None) {
							shown->base = *next;
						}
					}

					return next;
				}
			)
		);

		::hg::discard = input_.onInputChange(
			[input, target_, shown, writer = std::move(writeAxis_)](
				ref<const engine::reflow::InputChangeEvent> event_
			) mutable {
				const auto next = input->value();
				/* A linked axis follows the gesture of another one, so the delta of any axis makes it a move. */
				auto jump = event_.phase == engine::reflow::InputChangePhase::eCommit;
				for (auto i = 0u; i < input->axisCount(); ++i) {
					jump = jump && input->axis(i)->gestureDelta() == 0.;
				}

				/* An edit started before the next poll, after an old edit was dropped, is lost, never misdirected. */
				::hg::discard = target_->template edit<Subject_>(
					shown->key,
					[&](ref<Subject_> subject_) {
						for (auto i = 0u; i < input->axisCount(); ++i) {
							/* NaN equals NaN, otherwise an untouched NaN axis is written every time. */
							const auto bothNan = std::isnan(next[i]) && std::isnan(shown->base[i]);
							const auto same = next[i] == shown->base[i] || bothNan;
							if (same) {
								continue;
							}

							if constexpr (std::is_invocable_v<Write_&, ref<Subject_>, u32, f64, bool>) {
								std::invoke(writer, subject_, i, next[i], jump);

							} else {
								std::invoke(writer, subject_, i, next[i]);
							}
						}
						shown->base = next;
					}
				);
				return engine::reflow::EventResponse::eConsumed;
			}
		);
	}
}
