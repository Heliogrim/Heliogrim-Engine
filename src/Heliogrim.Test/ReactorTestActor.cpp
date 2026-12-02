#include "pch.h"

/**/

#include "ReactorTestActor.hpp"

#include <Engine.ACS/Archetype/ArchetypeDefinition.inl.hpp>

import Engine.ACS;
import Engine.Common;
import Engine.Serialization;
import Engine.Serialization.Structures;

using namespace ReactorTest;
using namespace hg::engine::serialization;

// Structured schemes are unused by these tests, but ComponentScheme<T> references them at link time.
#define REACTOR_TEST_STRUCTURE(Type_, Field_, Value_) 	template <> 	void access::Structure<Type_>::serialize(ref<const Type_> self_, mref<StructScopedSlot> record_) { 		record_.insertSlot<Value_>(#Field_) << self_.Field_; 	} 	template <> 	void access::Structure<Type_>::hydrate(ref<const StructScopedSlot> record_, ref<Type_> target_) { 		record_.getSlot<Value_>(#Field_) >> target_.Field_; 	}

REACTOR_TEST_STRUCTURE(Vitals, health, s32)

REACTOR_TEST_STRUCTURE(Shield, absorbed, s32)

#undef REACTOR_TEST_STRUCTURE

ShieldedActor::ShieldedActor(const ref<const ActorInitializer> initializer_) :
	InheritArchetype(initializer_) {}

PlainActor::PlainActor(const ref<const ActorInitializer> initializer_) :
	InheritArchetype(initializer_) {}

template class hg::InheritArchetype<ShieldedActor, Actor>;

template class hg::InheritArchetype<PlainActor, Actor>;
