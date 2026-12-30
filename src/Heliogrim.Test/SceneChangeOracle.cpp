#include "pch.h"

/**/

#include <Engine.ACS/Archetype/ArchetypeDefinition.inl.hpp>

#include "SpawnEngine.hpp"
#include "TestArchetypes.hpp"
#include "TestSupport.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Reflect;
import Engine.Serialization;
import Engine.Serialization.Structures;
import std;

using namespace HeliogrimApi;
using namespace hg::engine::acs;
using namespace hg;

namespace hg::test {
	// The one component of this test: a transform to move and a look that only changes the render state.
	struct OracleStub : InheritMeta<OracleStub, HierarchyComponent> {
	public:
		constexpr static ComponentTypeId typeId { "OracleStub"_typeId };

	public:
		using InheritMeta::InheritMeta;
		OracleStub() = delete;

	public:
		u32 look = 0u;

	public:
		void setLook(const u32 look_) noexcept {
			look = look_;
			markRender();
		}
	};

	// A second kind, so that readers can filter by it.
	struct OracleOtherStub : InheritMeta<OracleOtherStub, OracleStub> {
	public:
		constexpr static ComponentTypeId typeId { "OracleOtherStub"_typeId };

	public:
		using InheritMeta::InheritMeta;
		OracleOtherStub() = delete;
	};

	class OracleTicker :
		public InheritArchetype<OracleTicker, Actor> {
	public:
		using this_type = OracleTicker;
		constexpr static type_id typeId { "OracleTicker"_typeId };

		using layout = ActorLayout<Slot<"body", OracleStub, Children<Slot<"camera", OracleStub>>>>;

	public:
		explicit OracleTicker(ref<const ActorInitializer> initializer_) :
			InheritArchetype(initializer_) {}
	};
}

template <>
class hg::engine::serialization::access::Layout<hg::test::OracleStub> {
public:
	constexpr static std::array fields {
		HG_LAYOUT_RAW(hg::test::OracleStub, look, decltype(hg::test::OracleStub::look))
	};
};

template <>
void hg::engine::serialization::access::Structure<hg::test::OracleStub>::serialize(
	ref<const hg::test::OracleStub> self_,
	mref<StructScopedSlot> record_
) {
	record_.insertSlot<u32>("look") << self_.look;
}

template <>
void hg::engine::serialization::access::Structure<hg::test::OracleStub>::hydrate(
	ref<const StructScopedSlot> record_,
	ref<hg::test::OracleStub> target_
) {
	record_.getSlot<u32>("look") >> target_.look;
}

template class hg::InheritArchetype<hg::test::OracleTicker, Actor>;

namespace hg::test {
	namespace {
		/* The rules a frame and its readers follow outside the engine; each can be broken on its own. */
		struct Rules {
			bool advanceBeforeVisit = true;
			bool advanceAfterReadback = true;
			bool onlyReadbackWrites = true;
			bool physicsQueuesChildren = true;
			bool descendAttached = true;
			bool skipBelowMoved = true;
			bool recordReparent = true;
		};

		enum class Kind : u8 {
			eTransform,
			eLook
		};

		constexpr u32 none = ~0u;

		/* What the oracle knows of an actor, kept at write time. Part 0 is the root, part 1 hangs below it. */
		struct Item {
			ptr<Actor> actor = nullptr;
			Handle handle {};
			u32 cell = 0u;
			std::array<ptr<OracleStub>, 2> parts {};
			std::array<float, 2> local { 1.F, 1.F };
			std::array<u32, 2> look {};
			// Attachment to a component of another actor, which the engine does not have.
			u32 parent = none;
			u32 parentPart = 0u;
			std::vector<u32> children {};
		};

		/* What a reader holds of an actor. */
		struct Copy {
			std::array<float, 2> world {};
			std::array<u32, 2> look {};
		};

		using Visits = std::set<std::tuple<u32, u32, Kind>>; // NOLINT(ordered-container): sets are compared

		struct Reader {
			ChangeNumber seen {};
			uptr<ChangeCursor> cursor {};
			// One for transforms only, one for the look only, one for the second kind only.
			std::array<uptr<ChangeCursor>, 3> filtered {};
			std::map<u32, Copy> copies {}; // NOLINT(ordered-container): seeded picks need a stable order
			Visits expected {};
			// What the engine alone has to report: the written components and what is below them in their actor.
			Visits written {};
			std::vector<u32> queued {};
			// Every teleport since the last read, however long ago.
			std::set<std::pair<u32, u32>> jumps {}; // NOLINT(ordered-container): pair keys, test only
		};

		struct Totals {
			u32 late = 0u;
			u32 jumps = 0u;
			u32 moved = 0u;
			std::string why {};
		};

		[[nodiscard]] Transform scaled(const float value_) {
			return Transform({}, {}, math::vec3 { value_ });
		}

		/* @returns the first round in which a reader visited a wrong set or holds a wrong value, or `rounds_` */
		[[nodiscard]] u32 firstError(const u32 seed_, const u32 rounds_, const Rules rules_, ref<Totals> totals_) {
			constexpr auto cellCount = 4u;
			enum : u32 { physics, network, render };

			auto engine = ::hg::make_uptr<test_engine::SpawnEngine>();
			auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
			auto& clock = registry.changes();
			// The low half of the number wraps in the middle of the run.
			registry.debugStartChangesAt(ChangeNumber { (1uLL << 32u) - 600uLL });

			std::array<DomainId, cellCount> cells {};
			for (auto& cell : cells) {
				cell = registry.acquireDomain();
				// An anchor keeps the domain alive; nothing ever writes it.
				(void)registry.createActor<Actor>(cell, ActorInitializer { registry });
			}

			auto rng = std::mt19937 { seed_ };
			const auto pick = [&rng](const u32 count_) { return static_cast<u32>(rng() % count_); };

			std::map<u32, Item> live {}; // NOLINT(ordered-container): seeded picks need a stable order
			std::array<Reader, 3> readers {};
			for (auto& reader : readers) {
				reader.seen = ChangeNumber { clock.now().value - 1uLL };
				const auto cursorFor = [&](const type_id kind, const bool transform_, const bool render_) {
					return ::hg::make_uptr<ChangeCursor>(
						registry.addChangeReader(
							std::array {
								ChangeWish { .kind = kind, .values = { .transform = transform_, .render = render_ } }
							}
						)
					);
				};
				const auto stub = ::hg::refl::query_type_id<OracleStub>::result {}();
				const auto other = ::hg::refl::query_type_id<OracleOtherStub>::result {}();
				reader.cursor = cursorFor(stub, true, true);
				reader.filtered = {
					cursorFor(stub, true, false), cursorFor(stub, false, true), cursorFor(other, true, true)
				};
				// Nothing to report yet; `skipTo` counts only after a first read.
				registry.forEachChanged(*reader.cursor, [](ref<HierarchyComponent>, const ChangeKinds) {});
				for (const auto& cursor : reader.filtered) {
					registry.forEachChanged(*cursor, [](ref<HierarchyComponent>, const ChangeKinds) {});
				}
			}
			u32 nextId = 0u;
			u32 lookValue = 0u;
			float value = 1.F;
			bool good = true;

			const auto any = [&] {
				return std::next(live.begin(), pick(static_cast<u32>(live.size())))->first;
			};

			const auto refresh = [&](ref<Item> item_) {
				item_.actor = registry.resolve(item_.handle);
				item_.handle = registry.handleOf(*item_.actor);
				if (item_.actor->getArchetype() != nullptr) {
					auto* const ticker = static_cast<ptr<OracleTicker>>(item_.actor);
					item_.parts = { &ticker->get<"body">(), &ticker->get<"camera">() };
				}
			};

			const auto world = [&live](const u32 id_, const u32 part_) {
				float sum = 0.F;
				auto part = part_;
				for (auto id = id_; id != none;) {
					const auto& item = live.at(id);
					sum += item.local[0] + (part == 1u ? item.local[1] : 0.F);
					part = item.parentPart;
					id = item.parent;
				}
				return sum;
			};

			const auto worldOfEngine = [&live](const u32 id_, const u32 part_) {
				float sum = 0.F;
				auto part = part_;
				for (auto id = id_; id != none;) {
					const auto& item = live.at(id);
					sum += item.parts[0]->getLocalTransform().scale().x;
					sum += part == 1u ? item.parts[1]->getLocalTransform().scale().x : 0.F;
					part = item.parentPart;
					id = item.parent;
				}
				return sum;
			};

			const auto expect = [&](this const auto& self_, ref<Visits> visits_, const u32 id_, const bool root_) -> void {
				if (root_) {
					visits_.emplace(id_, 0u, Kind::eTransform);
				}
				visits_.emplace(id_, 1u, Kind::eTransform);
				for (const auto child : live.at(id_).children) {
					if (live.at(child).parentPart == 1u || root_) {
						self_(visits_, child, true);
					}
				}
			};

			const auto expectAll = [&](const u32 id_, const u32 part_) {
				for (auto& reader : readers) {
					expect(reader.expected, id_, part_ == 0u);
				}
			};

			const auto wrote = [](ref<Reader> reader_, const u32 id_, const u32 part_) {
				if (part_ == 0u) {
					reader_.written.emplace(id_, 0u, Kind::eTransform);
				}
				reader_.written.emplace(id_, 1u, Kind::eTransform);
			};

			const auto wroteAll = [&](const u32 id_, const u32 part_) {
				for (auto& reader : readers) {
					wrote(reader, id_, part_);
				}
			};

			const auto create = [&] {
				const auto id = nextId++;
				auto& item = live[id];
				item.cell = pick(cellCount);
				const auto domain = cells[item.cell];
				if (pick(3u) == 0u) {
					item.actor = registry.createActor<Actor>(domain, ActorInitializer { registry });
					item.parts[0] = id % 2u == 0u
						? &item.actor->addComponent<OracleStub>().value()
						: &item.actor->addComponent<OracleOtherStub>().value();
					item.parts[1] = &item.actor->addComponent<OracleOtherStub>().value();
					item.handle = registry.handleOf(*item.actor);

				} else {
					item.actor = registry.createActors(&OracleTicker::actorClass(), 1uLL, domain).front();
					item.handle = registry.handleOf(*item.actor);
					refresh(item);
				}
				// The structural record: every reader takes the whole state.
				for (auto& reader : readers) {
					reader.copies[id] = Copy { { world(id, 0u), world(id, 1u) }, {} };
				}
			};

			const auto write = [&] {
				const auto id = any();
				const auto part = pick(2u);
				auto& item = live.at(id);
				if (pick(6u) == 0u) {
					item.look[part] = ++lookValue;
					item.parts[part]->setLook(lookValue);
					readers[network].expected.emplace(id, part, Kind::eLook);
					readers[render].expected.emplace(id, part, Kind::eLook);
					for (auto& reader : readers) {
						reader.written.emplace(id, part, Kind::eLook);
					}

				} else if (pick(8u) == 0u) {
					// A jump counts even when the pose stays the same.
					item.local[part] = pick(2u) == 0u ? item.local[part] : value += 1.F;
					item.parts[part]->teleportTo(scaled(item.local[part]));
					expectAll(id, part);
					wroteAll(id, part);
					for (auto& reader : readers) {
						reader.jumps.emplace(id, part);
					}

				} else {
					const auto next = pick(5u) == 0u ? item.local[part] : value += 1.F;
					item.parts[part]->setLocalTransform(scaled(next));
					if (next != item.local[part]) {
						item.local[part] = next;
						expectAll(id, part);
						wroteAll(id, part);
					}
				}
			};

			// Stands in for the physics readback, which writes through the setters.
			const auto readback = [&] {
				// A body that physics moves is not attached to anything.
				const auto id = any();
				auto& item = live.at(id);
				if (item.parent != none) {
					return;
				}

				item.local[0] = value += 1.F;
				item.parts[0]->setLocalTransform(scaled(item.local[0]));
				expect(readers[network].expected, id, true);
				expect(readers[render].expected, id, true);
				// Physics skips the number of this write.
				wrote(readers[network], id, 0u);
				wrote(readers[render], id, 0u);
				Visits below {};
				expect(below, id, true);
				below.erase({ id, 0u, Kind::eTransform });
				readers[physics].expected.merge(below);
				readers[physics].copies.at(id).world[0] = world(id, 0u);
				if (rules_.physicsQueuesChildren) {
					readers[physics].queued.push_back(id);
				}
			};

			const auto attach = [&](const u32 id_, const u32 parent_, const u32 part_) {
				for (auto at = parent_; at != none; at = live.at(at).parent) {
					if (at == id_) {
						return;
					}
				}
				auto& item = live.at(id_);
				if (item.parent != none) {
					std::erase(live.at(item.parent).children, id_);
				}
				item.parent = parent_;
				item.parentPart = parent_ == none ? 0u : part_;
				if (parent_ != none) {
					live.at(parent_).children.push_back(id_);
				}
				if (rules_.recordReparent) {
					item.local[0] = value += 1.F;
					item.parts[0]->setLocalTransform(scaled(item.local[0]));
					wroteAll(id_, 0u);
				}
				expectAll(id_, 0u);
			};

			const auto read = [&](const u32 which_) {
				auto& reader = readers[which_];
				const auto seen = reader.seen;
				const auto number = rules_.advanceBeforeVisit ? registry.closeChanges() : clock.now();
				const auto now = clock.now();
				const bool behind = now.value - seen.value > TeleportList::window;

				std::unordered_map<ptr<const HierarchyComponent>, std::pair<u32, u32>> // NOLINT(ordered-container): lookup only
					names {};
				for (const auto& [id, item] : live) {
					names.emplace(item.parts[0], std::pair { id, 0u });
					names.emplace(item.parts[1], std::pair { id, 1u });
				}

				// Whether a component of another actor, that `id_` hangs below, moved as well.
				const auto belowMoved = [&](const u32 id_) {
					for (auto id = id_; live.at(id).parent != none; id = live.at(id).parent) {
						const auto& item = live.at(id);
						for (ptr<const HierarchyComponent> at = live.at(item.parent).parts[item.parentPart];
							at != nullptr; at = at->getParentComponent()) {
							if (isNewer(at->transformChanged(), seen, now)) {
								return true;
							}
						}
					}
					return false;
				};

				// Beyond the change window a reader reads all that lives.
				if (now.value - seen.value > changeWindow + 1uLL) {
					for (const auto& entry : live) {
						for (const auto part : { 0u, 1u }) {
							reader.written.emplace(entry.first, part, Kind::eTransform);
							reader.written.emplace(entry.first, part, Kind::eLook);
							reader.expected.emplace(entry.first, part, Kind::eTransform);
							if (which_ != physics) {
								reader.expected.emplace(entry.first, part, Kind::eLook);
							}
						}
					}
				}

				Visits visits {};
				Visits reported {};

				bool twice = false;
				const auto take = [&](const u32 id_, const u32 part_, const Kind kind_) {
					if (which_ == physics && kind_ == Kind::eLook) {
						return;
					}

					twice |= not visits.emplace(id_, part_, kind_).second;
					auto& copy = reader.copies.at(id_);
					if (kind_ == Kind::eLook) {
						copy.look[part_] = live.at(id_).parts[part_]->look;
						return;
					}

					auto part = part_;
					for (auto id = id_; id != none;) {
						const auto& item = live.at(id);
						const bool jump = registry.teleports().teleportedSince(*item.parts[part], seen, now);
						const bool own = reader.jumps.contains({ id, part }) || reader.jumps.contains({ id, 0u });
						good &= jump == (behind || own);
						totals_.jumps += jump && not behind ? 1u : 0u;
						part = item.parentPart;
						id = item.parent;
					}
					totals_.late += behind ? 1u : 0u;
					copy.world[part_] = worldOfEngine(id_, part_);
				};
				const auto once = [&](const u32 id_, const u32 part_) {
					if (not visits.contains({ id_, part_, Kind::eTransform })) {
						take(id_, part_, Kind::eTransform);
					}
				};
				// Takes all that is attached to one component of an actor, however deep.
				const auto descend = [&](this const auto& self_, const u32 id_, const u32 part_, const auto& fn_) -> void {
					for (const auto child : live.at(id_).children) {
						if (live.at(child).parentPart == part_) {
							fn_(child, 0u);
							fn_(child, 1u);
							self_(child, 0u, fn_);
							self_(child, 1u, fn_);
						}
					}
				};

				reader.cursor->skipTo(seen);
				registry.forEachChanged(
					*reader.cursor,
					[&](ref<HierarchyComponent> component_, const ChangeKinds kinds_) {
						const auto name = names.find(&component_);
						if (name == names.end()) {
							good = false;
							return;
						}

						const auto [id, part] = name->second;
						// Recorded before any filter or descent can hide a missing or doubled report.
						if (kinds_.render) {
							twice |= not reported.emplace(id, part, Kind::eLook).second;
						}
						if (kinds_.transform) {
							twice |= not reported.emplace(id, part, Kind::eTransform).second;
						}
						if (kinds_.render) {
							take(id, part, Kind::eLook);
						}
						if (kinds_.transform && not(rules_.skipBelowMoved && belowMoved(id))) {
							take(id, part, Kind::eTransform);
							if (rules_.descendAttached) {
								descend(id, part, [&](const u32 child_, const u32 at_) {
									take(child_, at_, Kind::eTransform);
								});
							}
						}
					}
				);
				// Filtered readers see the same changes, cut to their wish.
				const auto isOther = [&live](const u32 id_, const u32 part_) {
					const auto other = ::hg::refl::query_type_id<OracleOtherStub>::result {}();
					return live.at(id_).parts[part_]->getMetaClass()->is(other);
				};
				for (u32 wish = 0u; wish < reader.filtered.size(); ++wish) {
					auto& cursor = *reader.filtered[wish];
					Visits got {};
					cursor.skipTo(seen);
					registry.forEachChanged(
						cursor,
						[&](ref<HierarchyComponent> component_, const ChangeKinds kinds_) {
							const auto name = names.find(&component_);
							if (name == names.end()) {
								good = false;
								return;
							}

							const auto [id, part] = name->second;
							if (kinds_.render) {
								twice |= not got.emplace(id, part, Kind::eLook).second;
							}
							if (kinds_.transform) {
								twice |= not got.emplace(id, part, Kind::eTransform).second;
							}
						}
					);
					Visits cut {};
					std::ranges::copy_if(
						reported,
						std::inserter(cut, cut.end()),
						[&](const auto& visit_) {
							const auto& [id, part, kind] = visit_;
							return wish == 2u ? isOther(id, part) : kind == (wish == 0u ? Kind::eTransform : Kind::eLook);
						}
					);
					good &= got == cut;
				}
				// Physics skips the number of its readback, so it remembers what hangs below the bodies.
				for (const auto id : reader.queued) {
					once(id, 1u);
					descend(id, 0u, once);
					descend(id, 1u, once);
				}

				const bool values = std::ranges::all_of(
					live,
					[&](const auto& entry_) {
						const auto& [id, item] = entry_;
						const auto& copy = reader.copies.at(id);
						return copy.world[0] == world(id, 0u) && copy.world[1] == world(id, 1u) &&
							(which_ == physics || copy.look == item.look);
					}
				);
				const bool wrong = twice || not values || visits != reader.expected || reported != reader.written;
				if ((wrong || not good) && totals_.why.empty()) {
					totals_.why = std::format(
						"reader {}: twice {}, values {}, visited {}, expected {}, reported {}, written {}, answers {}",
						which_, twice, values, visits.size(), reader.expected.size(),
						reported.size(), reader.written.size(), good
					);
				}
				good &= not wrong;

				reader.queued.clear();
				reader.jumps.clear();
				reader.expected.clear();
				reader.written.clear();
				reader.seen = number;
			};

			const auto destroy = [&] {
				const auto id = any();
				while (not live.at(id).children.empty()) {
					attach(live.at(id).children.back(), none, 0u);
				}
				attach(id, none, 0u);
				auto* actor = live.at(id).actor;
				if (actor->getArchetype() != nullptr) {
					registry.destroyArchetypeActor(actor);

				} else {
					registry.destroyActor(::hg::move(actor));
				}
				for (auto& reader : readers) {
					reader.copies.erase(id);
					std::erase_if(reader.expected, [id](const auto& visit_) { return std::get<0>(visit_) == id; });
					std::erase_if(reader.written, [id](const auto& visit_) { return std::get<0>(visit_) == id; });
					std::erase_if(reader.jumps, [id](const auto& jump_) { return jump_.first == id; });
					std::erase(reader.queued, id);
				}
				live.erase(id);
			};

			const auto edit = [&] {
				for (auto i = pick(12u); i > 0u; --i) {
					const auto what = pick(24u);
					if (what < 12u) {
						write();

					} else if (what < 14u) {
						create();

					} else if (what < 16u && live.size() > 20uLL) {
						destroy();

					} else if (what < 19u) {
						auto& item = live.at(any());
						const auto to = pick(cellCount);
						if (to != item.cell) {
							item.cell = to;
							item.actor = registry.resolve(item.handle);
							item.handle = registry.handleOf(*registry.moveActor(item.actor, cells[to]));
							refresh(item);
						}

					} else if (what < 22u) {
						const auto child = any();
						const auto parent = pick(4u) == 0u ? none : any();
						attach(child, parent, pick(2u));

					} else if (what < 23u) {
						read(pick(2u) == 0u ? network : render);
					}
				}
			};

			// The stages of a frame close the number and drop the teleports that left the window.
			const auto sync = [&] {
				(void)registry.closeChanges();
				registry.teleports().prune(clock.now());
			};

			for (u32 i = 0u; i < 150u; ++i) {
				create();
			}

			u32 round = 0u;
			for (; round < rounds_ && good; ++round) {
				edit();

				sync();
				read(physics);

				for (auto i = pick(10u); i > 0u; --i) {
					readback();
					if (not rules_.onlyReadbackWrites) {
						write();
					}
				}
				// Physics is the only writer here and skips its own number.
				readers[physics].seen = clock.now();
				if (rules_.advanceAfterReadback) {
					(void)registry.closeChanges();
				}

				edit();
				sync();
				// Frames without a step or a read, so that readers fall behind the teleport window.
				if (pick(50u) == 0u) {
					// Half of them end around the window, where an error by one shows.
					const auto nearWindow = TeleportList::window - 5u + pick(5u);
					const auto frames = pick(2u) == 0u ? nearWindow : pick(2u * TeleportList::window);
					for (auto i = frames; i > 0u; --i) {
						sync();
					}
				}
				if (pick(2u) == 0u) {
					read(network);
				}
				if (pick(5u) == 0u) {
					read(render);
				}

				if (pick(3u) == 0u) {
					const auto domain = cells[pick(cellCount)];
					const auto* const region = registry.region(domain, &OracleTicker::actorClass());
					if (region != nullptr && region->chunkCount() > 0u) {
						const auto chunk = pick(static_cast<u32>(region->chunkCount()));
						registry.relocation().enqueue(
							registry.debugMoveRequest(domain, &OracleTicker::actorClass(), chunk).value()
						);
						registry.housekeep([&totals_](ref<const RelocationTable>) { ++totals_.moved; });
						for (auto& [id, item] : live) {
							refresh(item);
						}
					}
				}
			}

			for (const auto cell : cells) {
				registry.debugDestroyLive(cell);
			}
			return good ? rounds_ : round - 1u;
		}

		TEST(SceneChangeOracle, ReadersMatchTheOracle) {
			constexpr auto rounds = 400u;
			Totals totals {};

			for (u32 seed = 0u; seed < 40u; ++seed) {
				const auto round = firstError(seed, rounds, Rules {}, totals);

				ASSERT_EQ(round, rounds) << "seed " << seed << " round " << round << " " << totals.why;
			}

			std::println("late reads {}, jumps {}, compactions {}", totals.late, totals.jumps, totals.moved);
			EXPECT_GT(totals.late, 0u);
			EXPECT_GT(totals.jumps, 0u);
			EXPECT_GT(totals.moved, 0u);
		}

		TEST(SceneChangeOracle, OracleNoticesAMissingRule) {
			constexpr auto rounds = 400u;
			constexpr std::array<std::pair<std::string_view, bool Rules::*>, 7> rules {
				{
					{ "advance before the visit", &Rules::advanceBeforeVisit },
					{ "advance after the readback", &Rules::advanceAfterReadback },
					{ "only the readback writes", &Rules::onlyReadbackWrites },
					{ "physics queues children", &Rules::physicsQueuesChildren },
					{ "descend attached", &Rules::descendAttached },
					{ "skip below moved", &Rules::skipBelowMoved },
					{ "record reparent", &Rules::recordReparent }
				}
			};

			for (const auto& [name, rule] : rules) {
				auto broken = Rules {};
				broken.*rule = false;

				u32 caught = 0u;
				Totals totals {};
				for (u32 seed = 0u; seed < 10u; ++seed) {
					totals.why.clear();
					caught += firstError(seed, rounds, broken, totals) < rounds ? 1u : 0u;
					if (seed == 1u) {
						std::println("without \"{}\", seed 1: {}", name, totals.why);
					}
				}

				std::println("without \"{}\": caught in {} of 10 seeds", name, caught);
				EXPECT_EQ(caught, 10u) << name;
			}
		}

		TEST(SceneChangeOracle, ParallelWritersLoseNothing) {
			constexpr auto actorCount = 20000u;
			constexpr auto workers = 8u;
			auto engine = ::hg::make_uptr<test_engine::SpawnEngine>();
			auto& registry = *::hg::engine::ActorModule::get()->getRegistry();

			const auto domain = registry.acquireDomain();
			std::vector<ptr<OracleStub>> roots {};
			for (u32 id = 0u; id < actorCount; ++id) {
				std::array<ptr<OracleStub>, 2> parts {};
				if (id % 3u == 0u) {
					auto* const actor = registry.createActor<Actor>(domain, ActorInitializer { registry });
					parts[0] = &actor->addComponent<OracleStub>().value();
					parts[1] = &actor->addComponent<OracleStub>().value();

				} else {
					auto* const ticker = static_cast<ptr<OracleTicker>>(
						registry.createActors(&OracleTicker::actorClass(), 1uLL, domain).front()
					);
					parts = { &ticker->get<"body">(), &ticker->get<"camera">() };
				}
				// The look names the actor of a visited component.
				parts[0]->look = id;
				parts[1]->look = id;
				roots.push_back(parts[0]);
			}

			std::vector<u32> visited {};
			ChangeCursor cursor { registry.addChangeReader(
				std::array {
					ChangeWish { .kind = ::hg::refl::query_type_id<OracleStub>::result {}(), .values = { .transform = true, .render = true } }
				}
			) };
			for (u32 round = 0u; round < 200u; ++round) {
				const auto writes = [round](const u32 id_) { return (id_ * 2654435761u + round) % 7u < 3u; };
				const auto seen = registry.closeChanges();

				{
					std::vector<std::jthread> threads {};
					for (u32 worker = 0u; worker < workers; ++worker) {
						threads.emplace_back(
							[&roots, writes, round, worker] {
								for (u32 id = worker; id < actorCount; id += workers) {
									if (writes(id)) {
										roots[id]->setLocalTransform(scaled(static_cast<float>(round + 2u)));
									}
								}
							}
						);
					}
				}

				(void)registry.closeChanges();
				visited.assign(actorCount, 0u);
				cursor.debugReadUpTo(seen);
				registry.forEachChanged(
					cursor,
					[&roots, &visited](ref<HierarchyComponent> component_, const ChangeKinds kinds_) {
						auto& stub = static_cast<ref<OracleStub>>(component_);
						const auto part = &stub == roots[stub.look] ? 1u : 2u;
						visited[stub.look] += kinds_.transform && not kinds_.render ? part : 4u;
					}
				);

				for (u32 id = 0u; id < actorCount; ++id) {
					ASSERT_EQ(visited[id], writes(id) ? 3u : 0u) << "round " << round << " actor " << id;
				}
			}

			registry.debugDestroyLive(domain);
		}
	}
}
