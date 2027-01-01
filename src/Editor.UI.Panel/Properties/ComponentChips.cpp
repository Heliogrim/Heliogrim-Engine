#include "ComponentChips.hpp"

#include <Editor.UI/EditorUiComponentNames.hpp>
#include <Editor.UI/Widget/ClickChip.hpp>

#include "PropertyModel.hpp"

import Editor.UI;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	struct Chips {
		sptr<ClickChip> actor;
		Vector<std::pair<engine::acs::ComponentKey, sptr<ClickChip>>> components;
		engine::acs::ComponentKey shown;
	};

	[[nodiscard]] sptr<Widget> makeRow(ref<const ComponentChipsOptions> options_);

	[[nodiscard]] sptr<ClickChip> makeAddChip(ref<const ComponentChipsOptions> options_);

	void updateChips(
		ref<Chips> chips_,
		ref<uikit::OverflowRow> row_,
		ref<const Vector<PropertyComponent>> components_,
		ref<const std::function<void(ref<const engine::acs::ComponentKey>)>> onShow_
	);

	void markShown(ref<Chips> chips_, ref<uikit::OverflowRow> row_);
}

sptr<Widget> editor::ui::makeComponentChips(ComponentChipsOptions options_) {

	auto present = options_.actorName | map(
		[one = Vector<u8> { 0u }, none = Vector<u8> {}](ref<const String> name_) -> ref<const Vector<u8>> {
			return name_.empty() ? none : one;
		}
	);
	auto chips = uikit::makeForEach(
		listOf(::hg::move(present), IdentityFn {}),
		[options = ::hg::move(options_)](ref<const u8>, ref<const sptr<Signal<u8>>>) -> sptr<Widget> {
			return makeRow(options);
		}
	);
	chips->set<attr::BoxLayout::widthGrow>(1.F);
	return chips;
}

/**/

namespace {
	sptr<Widget> makeRow(ref<const ComponentChipsOptions> options_) {

		auto chips = make_sptr<Chips>();
		/* Read at the click, the row outlives a change of the actor. */
		chips->actor = makeClickChip(
			{},
			[actorKey = options_.actorKey, onShow = options_.onShow]() {
				auto key = engine::acs::ComponentKey {};
				if (actorKey.read(key) && onShow) {
					onShow(key);
				}
			},
			"panel.actor"
		);
		auto more = makeMoreChip({});
		more->onClick = [
				openTree = options_.openTree,
				weakMore = std::weak_ptr { more },
				weakActor = std::weak_ptr { chips->actor }
			]() {
			const auto chip = weakMore.lock();
			const auto actor = weakActor.lock();
			if (openTree && chip != nullptr && actor != nullptr) {
				openTree(chip, actor);
			}
		};
		auto row = uikit::makeOverflowRow(more, makeAddChip(options_));
		/* The row holds the chips as long as it reports. */
		row->onOverflow = [
			weakMore = std::weak_ptr { more },
			weakActor = std::weak_ptr { chips->actor }
		](
			const u32 hidden_,
			const bool currentHidden_
		) {
			/* Nothing is folded any more, so "+N" hides. */
			const auto chip = weakMore.lock();
			if (chip == nullptr) {
				return;
			}

			if (hidden_ == 0u) {
				moveFocusOut(chip, weakActor.lock());
			}
			chip->setLabel(String { std::format("+{} \u25BE", hidden_) });
			chip->setOn(currentHidden_);
		};
		row->setItems({ chips->actor });

		watch(*chips->actor, "name", options_.actorName, [chip = chips->actor.get()](ref<const String> name_) {
			chip->setLabel(name_);
		});
		watch(
			*row,
			"components",
			options_.components,
			[chips, row = row.get(), onShow = options_.onShow](ref<const Vector<PropertyComponent>> components_) {
				updateChips(*chips, *row, components_, onShow);
			}
		);
		watch(*row, "shown", options_.shown, [chips, row = row.get()](ref<const engine::acs::ComponentKey> key_) {
			chips->shown = key_;
			markShown(*chips, *row);
		});

		auto padded = make_sptr<uikit::Stack>(ReflowClassList { EditorUiComponentNames::componentChips });
		padded->set<attr::BoxLayout::widthGrow>(1.F);
		padded->addChild(::hg::move(row));
		return padded;
	}

	sptr<ClickChip> makeAddChip(ref<const ComponentChipsOptions> options_) {

		auto add = makeClickChip("Add", {}, "panel.add");
		add->setEnabled(false);
		watch(
			*add,
			"tooltip",
			options_.actorKey,
			[chip = wptr<ClickChip> { add }, tooltips = options_.tooltips](ref<const engine::acs::ComponentKey> key_) {
				const auto target = chip.lock();
				const auto service = tooltips.lock();
				if (target == nullptr || service == nullptr) {
					return;
				}

				const auto* const actor = service::resolveActor(key_);
				const auto fixed = actor != nullptr && actor->getArchetype() != nullptr;
				service->attach(
					target,
					uikit::TooltipContent {
						.text = fixed ?
							"This kind of actor has a fixed set of components." :
							"Adding components is not available here yet."
					}
				);
			}
		);
		return add;
	}

	void updateChips(
		ref<Chips> chips_,
		ref<uikit::OverflowRow> row_,
		ref<const Vector<PropertyComponent>> components_,
		ref<const std::function<void(ref<const engine::acs::ComponentKey>)>> onShow_
	) {

		auto next = decltype(chips_.components) {};
		next.reserve(components_.size());
		for (const auto& component : components_) {
			const auto kept = ::hg::FindIf(chips_.components, [&](const auto& entry_) {
				return service::sameSubject(entry_.first, component.key);
			});
			auto chip = kept != chips_.components.end() ?
				kept->second :
				makeClickChip({}, [onShow = onShow_, key = component.key]() {
					if (onShow) {
						onShow(key);
					}
				});
			chip->setLabel(chipLabelOf(component));
			next.emplace_back(component.key, ::hg::move(chip));
		}

		const auto chipOf = [](const auto& entry_) -> ref<const sptr<ClickChip>> { return entry_.second; };
		const auto sameChips = std::ranges::equal(next, chips_.components, {}, chipOf, chipOf);
		if (not sameChips) {
			for (const auto& [key, chip] : chips_.components) {
				if (std::ranges::none_of(next, [&](const auto& entry_) { return entry_.second == chip; })) {
					moveFocusOut(chip, chips_.actor);
				}
			}
			chips_.components = ::hg::move(next);

			auto items = Vector<sptr<Widget>> {};
			items.emplace_back(chips_.actor);
			for (const auto& [key, chip] : chips_.components) {
				items.emplace_back(chip);
			}
			row_.setItems(items);
		}

		markShown(chips_, row_);
	}

	void markShown(ref<Chips> chips_, ref<uikit::OverflowRow> row_) {

		chips_.actor->setOn(service::isActorKey(chips_.shown));
		auto current = Opt<u32> {};
		for (auto i = 0u; i < chips_.components.size(); ++i) {
			const auto& [key, chip] = chips_.components[i];
			const auto on = service::sameSubject(key, chips_.shown);
			chip->setOn(on);
			if (on) {
				current = i + 1u;
			}
		}
		row_.setCurrent(current);
	}
}
