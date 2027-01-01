#include "PropertyRows.hpp"

import Editor.UI;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace hg::editor::ui::service {
	sptr<uikit::VerticalLayout> makeRows() {
		auto rows = make_sptr<uikit::FilterColumn>();
		rows->set<attr::BoxLayout::widthGrow>(1.F);
		return rows;
	}

	sptr<Widget> makeVectorRow(
		ref<const PropertyContext> context_,
		const StringView label_,
		sptr<uikit::InputVec> input_
	) {
		auto row = make_sptr<ContextMenuProvider>();
		/* The row owns the input, so the menu holds it weakly. */
		::hg::discard = row->onContextMenu(
			[
				target = context_.target,
				weak = std::weak_ptr<uikit::InputVec> { input_ }
			](ref<const ContextMenuEvent> event_) {
				const auto input = weak.lock();
				if (input == nullptr || not input->isEditable()) {
					return EventResponse::eUnhandled;
				}

				const auto key = target->key();
				auto response = EventResponse::eUnhandled;
				for (auto i = 0u; i < input->axisCount(); ++i) {
					if (not input->axis(i)->isChanged()) {
						continue;
					}

					auto item = event_.builder.addItem(std::format("reset-{}", i));
					item.setTitle(std::format("Reset {}", input->letter(i)));
					item.setAction([target, key, weak, i] {
						const auto axes = weak.lock();
						if (axes != nullptr && axes->isEditable() && sameSubject(key, target->key())) {
							axes->resetAxis(i);
						}
						return true;
					});
					response = EventResponse::eHandled;
				}
				return response;
			}
		);
		row->setContent(uikit::makeFieldRow(label_, std::move(input_)));
		return row;
	}

	void explain(ref<const PropertyContext> context_, ref<const sptr<Widget>> row_, String reason_) {
		if (const auto tooltips = context_.tooltips.lock(); tooltips != nullptr) {
			tooltips->attach(row_, uikit::TooltipContent { .text = std::move(reason_), .kbd = {} });
		}
	}
}
