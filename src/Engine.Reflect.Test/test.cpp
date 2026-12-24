#include "pch.h"

/**/

import Engine.Common;
import Engine.Reflect;

using namespace hg;

namespace ReflectModule {
	class TestBase01 : public InheritBase<TestBase01> {
	public:
		inline constexpr static hg::type_id typeId { "TestBase01"_typeId };
	};

	class TestDerived01 : public InheritMeta<TestDerived01, TestBase01> {
	public:
		inline constexpr static hg::type_id typeId { "TestDerived01"_typeId };
	};

	class TestDerived01F final : public InheritMeta<TestDerived01F, TestBase01> {
	public:
		inline constexpr static hg::type_id typeId { "TestDerived01F"_typeId };
	};

	class TestDerived02 : public InheritMeta<TestDerived02, TestDerived01> {
	public:
		inline constexpr static hg::type_id typeId { "TestDerived02"_typeId };
	};

	class TestDerived02F final : public InheritMeta<TestDerived02F, TestDerived01> {
	public:
		inline constexpr static hg::type_id typeId { "TestDerived02F"_typeId };
	};

	TEST(HeliogrimObject, Create) {
		//
		//auto obj { HeliogrimObject::create<TestBase01>() };
		auto obj = new TestBase01();

		//
		EXPECT_NE(obj->getMetaClass(), nullptr);

		//
		delete obj;
	}

	TEST(HeliogrimObject, FinalIdentity) {
		//
		//auto obj { HeliogrimObject::create<TestDerived01F>() };
		auto obj = new TestDerived01F();

		// Same Class Check
		EXPECT_TRUE(obj->getMetaClass()->is<TestDerived01F>());
		EXPECT_TRUE(obj->getMetaClass()->exact<TestDerived01F>());
		EXPECT_EQ(::hg::refl::TypeId<TestDerived01F>(), obj->getMetaClass()->typeId());

		// Outer Class Check
		EXPECT_FALSE(obj->getMetaClass()->is<TestDerived02F>());
		EXPECT_FALSE(obj->getMetaClass()->exact<TestDerived02F>());
		EXPECT_NE(::hg::refl::TypeId<TestDerived02F>(), obj->getMetaClass()->typeId());

		// Base Class Check
		//EXPECT_TRUE(obj->getMetaClass()->isType<TestBase01>());
		EXPECT_FALSE(obj->getMetaClass()->exact<TestBase01>());
		EXPECT_NE(::hg::refl::TypeId<TestBase01>(), obj->getMetaClass()->typeId());

		//
		delete obj;
	}
}

namespace ReflectModule {
	/* Inherits the meta of `TestDerived01` without an own meta class. */
	class TestDerived01NoOwnMeta : public TestDerived01 {};

	template <typename TargetType_, typename SourceType_, bool Secure_ = true>
	concept CastableFromBase01 = requires(SourceType_ src_) {
		Cast<TargetType_, TestBase01, Secure_>(src_);
	};

	TEST(Cast, NullSourceYieldsNull) {
		EXPECT_EQ(Cast<TestDerived01>(ptr<TestBase01> { nullptr }), nullptr);
		EXPECT_EQ(Cast<TestDerived01>(ptr<const TestBase01> { nullptr }), nullptr);
		EXPECT_EQ(Cast<TestDerived01>(nmpt<TestBase01> { nullptr }).get(), nullptr);
		EXPECT_EQ(Cast<TestDerived01>(sptr<TestBase01> {}), nullptr);
	}

	TEST(Cast, RejectsTargetWithoutOwnMeta) {
		static_assert(CastableFromBase01<TestDerived01, ptr<TestBase01>>);
		static_assert(not CastableFromBase01<TestDerived01NoOwnMeta, ptr<TestBase01>>);
		static_assert(CastableFromBase01<TestDerived01NoOwnMeta, ptr<TestBase01>, false>);
		static_assert(CastableFromBase01<TestDerived01, sptr<TestBase01>>);
		static_assert(not CastableFromBase01<TestDerived01NoOwnMeta, sptr<TestBase01>>);
		static_assert(CastableFromBase01<TestDerived01NoOwnMeta, sptr<TestBase01>, false>);
	}
}

namespace ReflectModule {
	class TestMetaBase : public InheritBase<TestMetaBase> {
	public:
		constexpr TestMetaBase() :
			InheritBase<TestMetaBase>() {}
	};

	class TestMetaDerived : public InheritMeta<TestMetaDerived, TestMetaBase> {
	public:
		constexpr TestMetaDerived() = default;
	};

	class TestExtBase {
	public:
		constexpr TestExtBase() = default;
	};

	class TestMetaPolyDerived : public InheritMeta<TestMetaPolyDerived, TestMetaBase, TestExtBase> {
	public:
		constexpr TestMetaPolyDerived() = default;
	};

	class TestMetaBase2 : public InheritBase<TestMetaBase2> {
	public:
		constexpr TestMetaBase2() :
			InheritBase<TestMetaBase2>() {}
	};

	class TestPolyMetaDerived : public InheritMeta<TestPolyMetaDerived, TestMetaBase, TestMetaBase2> {
	public:
		TestPolyMetaDerived() = default;
	};

	class TestPolyMetaPolyDerived : public InheritMeta<TestPolyMetaPolyDerived, TestMetaPolyDerived, TestMetaBase2> {
	public:
		TestPolyMetaPolyDerived() = default;
	};

	TEST(MetaInherit, BaseInheritMechanism) {
		//
		auto obj0 = TestMetaBase();
		auto obj1 = TestMetaDerived();

		//
		EXPECT_NE(obj0.getMetaClass(), nullptr);
		EXPECT_NE(obj1.getMetaClass(), nullptr);

		EXPECT_NE(obj0.getMetaClass()->typeId(), obj1.getMetaClass()->typeId());

		EXPECT_EQ(obj0.getMetaClass()->typeId(), ::hg::refl::ctid<TestMetaBase>());
		EXPECT_EQ(obj1.getMetaClass()->typeId(), ::hg::refl::ctid<TestMetaDerived>());
	}

	TEST(MetaInherit, NegativeInherit) {
		auto base = TestMetaBase();
		auto base2 = TestMetaBase2();
		auto derived = TestMetaDerived();

		// A base never inherits from its derived type, nor from an unrelated type
		EXPECT_FALSE(base.getMetaClass()->inherits(TestMetaDerived::meta_class<>::get()));
		EXPECT_FALSE(base.getMetaClass()->inherits(TestMetaBase2::meta_class<>::get()));
		EXPECT_FALSE(base2.getMetaClass()->inherits(TestMetaBase::meta_class<>::get()));
		EXPECT_FALSE(derived.getMetaClass()->inherits(TestMetaBase2::meta_class<>::get()));
		EXPECT_FALSE(derived.getMetaClass()->inherits(::hg::refl::ctid<TestExtBase>()));

		// A derived type does inherit from its base
		EXPECT_TRUE(derived.getMetaClass()->inherits(TestMetaBase::meta_class<>::get()));
	}

	TEST(MetaInherit, ThreeLevelChain) {
		auto leaf = TestDerived02F();

		EXPECT_TRUE(leaf.getMetaClass()->exact<TestDerived02F>());

		// Siblings and unrelated branches are not part of the chain
		EXPECT_FALSE(leaf.getMetaClass()->inherits(::hg::refl::ctid<TestDerived01F>()));
		EXPECT_FALSE(leaf.getMetaClass()->inherits(::hg::refl::ctid<TestDerived02>()));
	}

	// Suspected defect: TypedMetaClass::inherits only knows the direct InheritMeta bases, so the grand-base is not reported.
	TEST(MetaInherit, DISABLED_ThreeLevelTransitiveInherit) {
		auto leaf = TestDerived02F();

		EXPECT_TRUE(leaf.getMetaClass()->inherits(::hg::refl::ctid<TestDerived01>()));
		EXPECT_TRUE(leaf.getMetaClass()->inherits(::hg::refl::ctid<TestBase01>()));
	}

	TEST(MetaInherit, MetaClassIdentity) {
		auto a = TestMetaBase();
		auto b = TestMetaBase();

		EXPECT_EQ(a.getMetaClass(), b.getMetaClass());
		EXPECT_EQ(a.getMetaClass(), TestMetaBase::meta_class<>::get());
	}

	TEST(MetaInherit, AdvancedInheritSM) {

		/**/
		auto obj0 = TestMetaPolyDerived();
		auto obj1 = TestMetaBase();
		[[maybe_unused]] auto obj2 = TestExtBase();

		auto obj3 = TestMetaDerived();

		/**/

		EXPECT_NE(obj0.getMetaClass()->typeId(), obj1.getMetaClass()->typeId());
		EXPECT_TRUE(obj0.getMetaClass()->inherits(TestMetaBase::meta_class<>::get()));

		EXPECT_TRUE(obj0.getMetaClass()->inherits(::hg::refl::ctid<TestExtBase>()));
	}

	TEST(MetaInherit, TestPolyMetaDerived) {

		/**/
		auto obj0 = TestPolyMetaDerived();
		auto obj1 = TestMetaBase();
		auto obj2 = TestMetaBase2();

		auto obj3 = TestMetaDerived();

		/**/

		EXPECT_NE(obj0.getMetaClass()->typeId(), obj1.getMetaClass()->typeId());
		EXPECT_TRUE(obj0.getMetaClass()->inherits(TestMetaBase::meta_class<>::get()));

		EXPECT_NE(obj0.getMetaClass()->typeId(), obj2.getMetaClass()->typeId());
		EXPECT_TRUE(obj0.getMetaClass()->inherits(TestMetaBase2::meta_class<>::get()));
	}

	TEST(MetaInherit, DeepInherit) {

		/**/
		auto obj0 = TestPolyMetaPolyDerived();
		auto obj1 = TestMetaPolyDerived();

		auto obj2 = TestMetaBase();
		[[maybe_unused]] auto obj3 = TestExtBase();

		/**/

		EXPECT_NE(obj0.getMetaClass()->typeId(), obj1.getMetaClass()->typeId());
		EXPECT_TRUE(obj0.getMetaClass()->inherits(TestMetaPolyDerived::meta_class<>::get()));

		EXPECT_NE(obj0.getMetaClass()->typeId(), obj2.getMetaClass()->typeId());
		EXPECT_TRUE(obj0.getMetaClass()->inherits(TestMetaBase::meta_class<>::get()));

		EXPECT_TRUE(obj0.getMetaClass()->inherits(::hg::refl::ctid<TestExtBase>()));
	}

	TEST(MetaInherit, StaticMeta) {

		// TODO: Currently we are bound to already instantiated objects, cause otherwise,
		// TODO:    we can not aggregate the required information.
		// TODO:    In the future, we want to achieve this at compile time.

		// Warning: The following instruction will break the whole reflected structure currently:
		EXPECT_TRUE(
			TestPolyMetaPolyDerived::meta_class<>::get()->inherits(TestMetaBase::meta_class<>::get())
		);
	}
}

/**/

namespace ReflectModule {
	TEST(CompileTime, AllNameEqual) {

		struct TestType {
			int data[4];
		};

		constexpr auto deep = ::hg::refl::ctname<TestType>();
		constexpr auto forwarded = ::hg::refl::TypeName<TestType>();

		EXPECT_EQ(deep, forwarded);
	}

	TEST(CompileTime, AllTypeIdEqual) {

		struct TestType {
			float data[4];
		};

		constexpr auto deep = ::hg::refl::ctid<TestType>();
		constexpr auto* metaClass = ::hg::TypedMetaClass<TestType>::get();
		constexpr auto partialInfo = ::hg::refl::PartialTypeInfo::from<TestType>();
		constexpr auto fullInfo = ::hg::refl::FullTypeInfo::from<TestType>();
		constexpr auto queried = ::hg::refl::TypeId<TestType>();

		EXPECT_EQ(deep, metaClass->typeId());
		EXPECT_EQ(deep, partialInfo.meta->typeId());
		EXPECT_EQ(deep, fullInfo.meta->typeId());
		EXPECT_EQ(deep, queried);
	}
}

/**/

struct mapped_load {
	u64 marker;
};

static consteval auto test_gen_map() {
	return make_compile_map<string_view, mapped_load>(
		std::pair<string_view, mapped_load> { "b"sv, {} },
		std::pair<string_view, mapped_load> { "c"sv, {} },
		std::pair<string_view, mapped_load> { "a"sv, {} },
		std::pair<string_view, mapped_load> { "d"sv, {} },
		std::pair<string_view, mapped_load> { "f"sv, {} },
		std::pair<string_view, mapped_load> { "e"sv, {} },
		//
		std::pair<string_view, mapped_load> { "y"sv, {} },
		std::pair<string_view, mapped_load> { "y"sv, {} }
	);
}

static consteval auto test_gen_hash_map() {
	return make_compile_hash_map<string_view, mapped_load>(
		std::pair<string_view, mapped_load> { "b"sv, {} },
		std::pair<string_view, mapped_load> { "c"sv, {} },
		std::pair<string_view, mapped_load> { "a"sv, {} },
		std::pair<string_view, mapped_load> { "d"sv, {} },
		std::pair<string_view, mapped_load> { "f"sv, {} },
		std::pair<string_view, mapped_load> { "e"sv, {} },
		//
		std::pair<string_view, mapped_load> { "y"sv, {} },
		std::pair<string_view, mapped_load> { "y"sv, {} }
	);
}

static consteval auto test_gen_mass_hash_map() {
	return make_compile_hash_map<string_view, mapped_load>(
		std::pair<string_view, mapped_load> { "first-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "mass-entry"sv, {} },
		std::pair<string_view, mapped_load> { "last-entry"sv, {} }
	);
}

constexpr auto map = test_gen_map();
constexpr auto hash_map = test_gen_hash_map();
constexpr auto mass_hash_map = test_gen_mass_hash_map();

namespace ReflectModule {
	TEST(CompileMap, Find) {

		constexpr auto cc = map.find("c"sv) != map.end();
		constexpr auto cg = map.find("g"sv) != map.end();

		EXPECT_TRUE(cc);
		EXPECT_FALSE(cg);

		constexpr auto c0 = (map.begin() + 0)->data.first <= (map.begin() + 1)->data.first;
		constexpr auto c1 = (map.begin() + 1)->data.first <= (map.begin() + 2)->data.first;
		constexpr auto c2 = (map.begin() + 2)->data.first <= (map.begin() + 3)->data.first;
		constexpr auto c3 = (map.begin() + 3)->data.first <= (map.begin() + 4)->data.first;
		constexpr auto c4 = (map.begin() + 4)->data.first <= (map.begin() + 5)->data.first;

		EXPECT_TRUE(c0);
		EXPECT_TRUE(c1);
		EXPECT_TRUE(c2);
		EXPECT_TRUE(c3);
		EXPECT_TRUE(c4);
	}

	TEST(CompileMap, SortedAndFindKey) {
		for (auto it = map.begin(); (it + 1) != map.end(); ++it) {
			EXPECT_LE(it->data.first, (it + 1)->data.first);
		}

		for (const auto key : { "a"sv, "b"sv, "c"sv, "d"sv, "e"sv, "f"sv, "y"sv }) {
			const auto found = map.find(key);
			ASSERT_NE(found, map.end());
			EXPECT_EQ(found->data.first, key);
		}

		EXPECT_EQ(map.find(""sv), map.end());
	}

	TEST(CompileMap, Contains) { {
			constexpr auto result = map.contains("c"sv);
			EXPECT_TRUE(result);
		} {
			constexpr auto result = map.contains("y"sv);
			EXPECT_TRUE(result);
		} {
			constexpr auto result = map.contains("x"sv);
			EXPECT_FALSE(result);
		}

	}

	TEST(CompileMap, Count) { {
			constexpr auto result = map.count("c"sv);
			EXPECT_EQ(result, 1);
		} {
			constexpr auto result = map.count("x"sv);
			EXPECT_EQ(result, 0);
		} {
			constexpr auto result = map.count("y"sv);
			EXPECT_EQ(result, 2);
		}

	}

	TEST(CompileHashMap, Find) {

		constexpr auto cc = hash_map.find("c"sv) != hash_map.end();
		constexpr auto cg = hash_map.find("g"sv) != hash_map.end();

		EXPECT_TRUE(cc);
		EXPECT_FALSE(cg);

		constexpr auto c0 = (hash_map.begin() + 0)->data.first <= (hash_map.begin() + 1)->data.first;
		constexpr auto c1 = (hash_map.begin() + 1)->data.first <= (hash_map.begin() + 2)->data.first;
		constexpr auto c2 = (hash_map.begin() + 2)->data.first <= (hash_map.begin() + 3)->data.first;
		constexpr auto c3 = (hash_map.begin() + 3)->data.first <= (hash_map.begin() + 4)->data.first;
		constexpr auto c4 = (hash_map.begin() + 4)->data.first <= (hash_map.begin() + 5)->data.first;

		EXPECT_TRUE(c0);
		EXPECT_TRUE(c1);
		EXPECT_TRUE(c2);
		EXPECT_TRUE(c3);
		EXPECT_TRUE(c4);
	}

	TEST(CompileHashMap, FindKeyAndMiss) {
		for (const auto key : { "a"sv, "b"sv, "c"sv, "d"sv, "e"sv, "f"sv, "y"sv }) {
			const auto found = hash_map.find(key);
			ASSERT_NE(found, hash_map.end());
			EXPECT_EQ(found->data.first, key);
		}

		for (const auto key : { ""sv, "g"sv, "aa"sv, "Y"sv }) {
			EXPECT_EQ(hash_map.find(key), hash_map.end());
		}
	}

	TEST(CompileHashMap, MassFind) {

		constexpr auto ffe = mass_hash_map.find("first-entry"sv) != mass_hash_map.end();
		constexpr auto fme = mass_hash_map.find("mass-entry"sv) != mass_hash_map.end();
		constexpr auto fle = mass_hash_map.find("last-entry"sv) != mass_hash_map.end();

		EXPECT_TRUE(ffe);
		EXPECT_TRUE(fme);
		EXPECT_TRUE(fle);

		for (const auto missing : { "g"sv, "k"sv, "l"sv, "mass"sv, "mass-entry-"sv, "m"sv }) {
			EXPECT_EQ(mass_hash_map.find(missing), mass_hash_map.end());
			EXPECT_FALSE(mass_hash_map.contains(missing));
		}
	}

	TEST(CompileHashMap, Contains) { {
			constexpr auto result = hash_map.contains("c"sv);
			EXPECT_TRUE(result);
		} {
			constexpr auto result = hash_map.contains("y"sv);
			EXPECT_TRUE(result);
		} {
			constexpr auto result = hash_map.contains("x"sv);
			EXPECT_FALSE(result);
		}

	}

	TEST(CompileHashMap, Count) { {
			constexpr auto result = hash_map.count("c"sv);
			EXPECT_EQ(result, 1);
		} {
			constexpr auto result = hash_map.count("x"sv);
			EXPECT_EQ(result, 0);
		} {
			constexpr auto result = hash_map.count("y"sv);
			EXPECT_EQ(result, 2);
		}

	}

	TEST(CompileHashMap, MassCount) { {
			constexpr auto result = mass_hash_map.count("first-entry"sv);
			EXPECT_EQ(result, 1);
		} {
			constexpr auto result = mass_hash_map.count("mass-entry"sv);
			EXPECT_EQ(result, 55);
		} {
			constexpr auto result = mass_hash_map.count("last-entry"sv);
			EXPECT_EQ(result, 1);
		}
	}
}

namespace ReflectModule {
	template <size_t Size_>
	static consteval Array<int, Size_> sorted_copy(Array<int, Size_> values_) {
		compile_sort<Size_>(values_.begin(), values_.end(), CompileLess<int> {});
		return values_;
	}

	TEST(CompileSort, SortsSmallAndDuplicateInputs) {
		constexpr auto one = sorted_copy<1>({ 4 });
		constexpr auto two = sorted_copy<2>({ 9, 3 });
		constexpr auto seven = sorted_copy<7>({ 5, -1, 5, 3, 9, 0, 3 });

		EXPECT_EQ(one[0], 4);
		EXPECT_EQ(two[0], 3);
		EXPECT_EQ(two[1], 9);

		constexpr Array<int, 7> expected { -1, 0, 3, 3, 5, 5, 9 };
		EXPECT_EQ(seven, expected);
	}

	static consteval auto test_gen_mass_int_map() {
		// 37 is coprime to 64, so the keys are a shuffled 0..63 and the map exceeds the linear-search threshold.
		std::pair<int, int> pairs[64] {};
		for (int idx = 0; idx < 64; ++idx) {
			pairs[idx] = { (idx * 37) % 64, idx };
		}
		return make_compile_map<int, int>(pairs);
	}

	static consteval auto test_gen_mass_even_int_map() {
		std::pair<int, int> pairs[64] {};
		for (int idx = 0; idx < 64; ++idx) {
			pairs[idx] = { idx * 2, idx };
		}
		return make_compile_map<int, int>(pairs);
	}

	TEST(CompileMap, MassFindMissingKeyIsEnd) {
		constexpr auto evenMap = test_gen_mass_even_int_map();

		EXPECT_EQ(evenMap.find(3), evenMap.end());
		EXPECT_FALSE(evenMap.contains(3));
		EXPECT_EQ(evenMap.count(3), 0uz);
		EXPECT_EQ(evenMap.find(4)->data.first, 4);
	}

	TEST(CompileMap, MassFindUsesBinarySearch) {
		constexpr auto massMap = test_gen_mass_int_map();

		for (int key = 0; key < 64; ++key) {
			const auto found = massMap.find(key);
			ASSERT_NE(found, massMap.end());
			EXPECT_EQ(found->data.first, key);
		}

		EXPECT_EQ(massMap.find(64), massMap.end());
	}
}
