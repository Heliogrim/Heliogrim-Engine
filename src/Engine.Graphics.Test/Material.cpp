#include "pch.h"

/**/

import Engine.Graphics;
import Engine.Graphics.Material;
import Engine.Graphics.Types;
import std;

using namespace hg;
using namespace hg::engine::graphics::material;

namespace GraphicsMaterial {
	namespace {
		[[nodiscard]] Material makeScalarMaterial(
			mref<uptr<MaterialParameterStorageBase>> storage_ = make_uptr<MaterialParameterStorage<u32>>()
		);
	}

	TEST(MaterialTest, SetParamAcceptsMatchingStorageType) {
		auto material = makeScalarMaterial();

		EXPECT_TRUE(material.setParam("Scalar", 7u));

		EXPECT_EQ(material.getParam<u32>("Scalar"), 7u);
	}

	TEST(MaterialTest, SetParamRejectsMismatchedStorageType) {
		auto material = makeScalarMaterial();
		ASSERT_TRUE(material.setParam("Scalar", 7u));

		EXPECT_FALSE(material.setParam("Scalar", 2.5F));

		EXPECT_EQ(material.getParam<u32>("Scalar"), 7u);
	}

	TEST(MaterialTest, SetParamAcceptsLvalueAndConstArguments) {
		auto material = makeScalarMaterial();
		auto value = 3u;
		const auto constant = 5u;

		EXPECT_TRUE(material.setParam("Scalar", value));
		EXPECT_EQ(material.getParam<u32>("Scalar"), 3u);

		EXPECT_TRUE(material.setParam("Scalar", constant));
		EXPECT_EQ(material.getParam<u32>("Scalar"), 5u);
	}

	TEST(MaterialTest, SetParamCopiesATextureHandle) {
		using texture_type = smr<hg::engine::graphics::TextureResource>;
		auto material = makeScalarMaterial(make_uptr<MaterialParameterStorage<texture_type>>());
		const auto texture = texture_type {};

		EXPECT_TRUE(material.setParam("Scalar", texture));

		const auto stored = material.getParam<texture_type>(ParameterIdentifier { 0u }, traits::nothrow);
		ASSERT_NE(stored, None);
		EXPECT_EQ(*stored, nullptr);
		EXPECT_FALSE(material.setParam("Scalar", 7u));
	}

	TEST(MaterialTest, SetParamRejectsMissingStorage) {
		auto material = makeScalarMaterial(uptr<MaterialParameterStorageBase> {});

		EXPECT_FALSE(material.setParam("Scalar", 7u));
	}

	TEST(MaterialTest, NothrowGetParamChecksTypeAndIndex) {
		auto material = makeScalarMaterial();
		ASSERT_TRUE(material.setParam("Scalar", 7u));

		EXPECT_EQ(material.getParam<u32>(ParameterIdentifier { 0u }, traits::nothrow), 7u);
		EXPECT_EQ(material.getParam<float>(ParameterIdentifier { 0u }, traits::nothrow), None);
		EXPECT_EQ(material.getParam<u32>(ParameterIdentifier { 1u }, traits::nothrow), None);
		EXPECT_EQ(material.getParam<smr<hg::engine::graphics::TextureResource>>(ParameterIdentifier { 0u }, traits::nothrow), None);
	}

	TEST(MaterialTest, NothrowGetParamByNameChecksType) {
		auto material = makeScalarMaterial();
		ASSERT_TRUE(material.setParam("Scalar", 7u));

		EXPECT_EQ(material.getParam<u32>("Scalar", traits::nothrow), 7u);
		EXPECT_EQ(material.getParam<float>("Scalar", traits::nothrow), None);
	}

	TEST(MaterialTest, NothrowGetParamRejectsUnknownName) {
		const auto material = makeScalarMaterial();

		EXPECT_EQ(material.getParam<u32>("Missing", traits::nothrow), None);
	}

	TEST(MaterialTest, NameLookupStopsAtTheMaterialsParameters) {
		auto protoParams = Vector<MaterialPrototypeParameter> {};
		for (const auto name : { StringView { "Scalar" }, StringView { "Extra" } }) {
			protoParams.push_back(
				MaterialPrototypeParameter {
					ParameterIdentifier { static_cast<u16>(protoParams.size()) },
					String { name },
					hg::engine::accel::TransferDataType::eU32,
					make_uptr<MaterialParameterStorage<u32>>()
				}
			);
		}

		// the material holds fewer parameters than its prototype names
		auto params = Vector<MaterialParameter> {};
		params.push_back(MaterialParameter { make_uptr<MaterialParameterStorage<u32>>() });

		auto material = Material {
			Guid {},
			make_smr<MaterialPrototype>(Guid {}, String { "Proto" }, InlineAutoArray<MaterialEffect> {}, std::move(protoParams)),
			std::move(params)
		};

		EXPECT_FALSE(material.setParam("Extra", 7u));
		EXPECT_EQ(material.getParam<u32>("Extra", traits::nothrow), None);
		EXPECT_TRUE(material.setParam("Scalar", 7u));
	}

	TEST(MaterialTest, SetParamRejectsUnknownName) {
		auto material = makeScalarMaterial();

		EXPECT_FALSE(material.setParam("Missing", 7u));
	}
}

/**/

namespace GraphicsMaterial {
	namespace {
		Material makeScalarMaterial(mref<uptr<MaterialParameterStorageBase>> storage_) {

			auto protoParams = Vector<MaterialPrototypeParameter> {};
			protoParams.push_back(
				MaterialPrototypeParameter {
					ParameterIdentifier { 0u },
					String { "Scalar" },
					hg::engine::accel::TransferDataType::eU32,
					make_uptr<MaterialParameterStorage<u32>>()
				}
			);

			auto params = Vector<MaterialParameter> {};
			params.push_back(MaterialParameter { std::move(storage_) });

			return Material {
				Guid {},
				make_smr<MaterialPrototype>(Guid {}, String { "Proto" }, InlineAutoArray<MaterialEffect> {}, std::move(protoParams)),
				std::move(params)
			};
		}
	}
}
