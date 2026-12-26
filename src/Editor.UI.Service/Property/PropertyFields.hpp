#pragma once

#include "PropertyTarget.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::editor::ui::service {
	/* write_(ref<Subject_>, value); the value type is the slot type of the input. */
	template <class Subject_, class Input_, class Read_, class Write_>
	void bindField(ref<Input_> input_, ref<const sptr<PropertyTarget>> target_, Read_ read_, Write_ write_) {
		/* Key of the last read, the subject the shown value belongs to: an edited field defers its read. */
		auto shown = make_sptr<engine::acs::ComponentKey>();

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
			[input = std::addressof(input_), target_, shown, writer = std::move(write_)](ref<const engine::reflow::InputChangeEvent>) mutable {
				::hg::discard = target_->template edit<Subject_>(
					*shown,
					[&](ref<Subject_> subject_) { std::invoke(writer, subject_, input->value()); }
				);
				return engine::reflow::EventResponse::eConsumed;
			}
		);
	}

	/* Read only: disabled. */
	template <class Subject_, class Input_, class Read_>
	void bindField(ref<Input_> input_, ref<const sptr<PropertyTarget>> target_, Read_ read_) {
		engine::reflow::bindSlot<engine::reflow::attr::InputData::value>(
			input_,
			target_->template read<Subject_>(std::move(read_))
		);
		input_.disable();
	}
}
