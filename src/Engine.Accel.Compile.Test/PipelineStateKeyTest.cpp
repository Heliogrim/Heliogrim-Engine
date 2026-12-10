#include "pch.h"

/**/

#include "IrSpirvGate.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif

import Engine.Accel.Compile;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Common;
import Engine.Graphics.Types;

using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel;
using namespace hg::engine::graphics;
using namespace hg;

namespace AccelCompile {
	namespace {
		constexpr auto childEnv = "HG_PIPELINE_KEY_CHILD";

		[[nodiscard]] PipelineStateKey sampleKey() {
			auto key = PipelineStateKey {};
			key.shaders.stages = { { .mod = 1uLL, .toggles = 2uLL, .outputs = 3uLL } };
			key.shaders.follows = 1uLL;
			key.shaders.tier = Tier::eBuild;
			key.state.colorFormats = { TextureFormat::eR16G16Sfloat };
			key.state.viewMask = 0x3FuL;
			key.state.raster.blend = {
				{ .enabled = true, .srcColor = BlendFactor::eSrcAlpha, .dstColor = BlendFactor::eOneMinusSrcAlpha }
			};

			return key;
		}

		[[nodiscard]] Vector<u8> bytesOf(ref<const PipelineStateKey> key_) {
			auto bytes = Vector<u8> {};
			writeKeyBytes(key_, bytes);
			return bytes;
		}

		[[nodiscard]] String hexOf(std::span<const u8> bytes_) {
			auto hex = String {};
			for (const auto byte : bytes_) {
				hex += std::format("{:02x}", byte);
			}

			return hex;
		}

		/* the IBL LUT effect (vertex and fragment stage) composed as one pipeline at the Build tier */
		[[nodiscard]] Vector<u8> iblLutKeyBytes() {
			const auto vertex = readShader("brdf/brdfLut.gen.vs.asl");
			const auto fragment = readShader("brdf/brdfLut.gen.fs.asl");
			EXPECT_TRUE(vertex.has_value() && fragment.has_value());
			if (not (vertex.has_value() && fragment.has_value())) {
				return {};
			}

			const auto stages = std::array {
				GateStage { *vertex, EntryKind::eVertex },
				GateStage { *fragment, EntryKind::eFragment }
			};

			const auto resolver = GateResolver { [](StringView name_) { return readShader(name_); } };

			auto key = PipelineKey {};
			const auto composed = composeStages(stages, {}, resolver, Tier::eBuild, &key);
			EXPECT_TRUE(composed.has_value()) << (composed.has_value() ? "" : composed.error());
			EXPECT_FALSE(key.stages.empty()) << "composing did not cache under pipelineKeyOf";

			auto bytes = Vector<u8> {};
			writeKeyBytes(key, bytes);
			return bytes;
		}

		/* any other effect than the IBL LUT: the first engine shader as a single-stage pipeline */
		void composeOtherEffect() {
			const auto shaders = engineShaders();
			ASSERT_FALSE(shaders.empty());
			const auto source = readShader(shaders.front().first);
			ASSERT_TRUE(source.has_value());
			const auto stages = std::array { GateStage { *source, shaders.front().second } };
			const auto resolver = GateResolver { [](StringView name_) { return readShader(name_); } };
			const auto composed = composeStages(stages, {}, resolver, Tier::eBuild);
			EXPECT_TRUE(composed.has_value()) << (composed.has_value() ? "" : composed.error());
		}

		[[nodiscard]] std::filesystem::path testExePath() {
			#if defined(_WIN32)
			std::wstring buffer(32768uLL, L'\0');
			const auto length = ::GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
			if (length > 0uL && length < buffer.size()) {
				buffer.resize(length);
				return std::filesystem::path { buffer };
			}

			#endif
			return std::filesystem::absolute(::testing::internal::GetArgvs().front());
		}

		void setChildEnv(const ptr<const char> value_) {
			#if defined(_WIN32)
			_putenv_s(childEnv, value_ != nullptr ? value_ : "");
			#else
			if (value_ != nullptr) {
				setenv(childEnv, value_, 1);

			} else {
				unsetenv(childEnv);
			}
			#endif
		}
	}

	TEST(PipelineStateKey, EqualKeysWriteEqualBytes) {
		EXPECT_EQ(bytesOf(sampleKey()), bytesOf(sampleKey()));
		EXPECT_EQ(PipelineStateKeyHash {}(sampleKey()), PipelineStateKeyHash {}(sampleKey()));
	}

	TEST(PipelineStateKey, ViewMaskChangesBytes) {
		auto other = sampleKey();
		other.state.viewMask = 0xFuL;
		EXPECT_NE(bytesOf(sampleKey()), bytesOf(other));
	}

	TEST(PipelineStateKey, KindChangesBytes) {
		auto other = sampleKey();
		other.kind = PipelineKind::eCompute;
		EXPECT_NE(bytesOf(sampleKey()), bytesOf(other));
	}

	TEST(PipelineStateKey, SamplesChangeBytes) {
		auto other = sampleKey();
		other.state.samples = 4u;
		EXPECT_NE(bytesOf(sampleKey()), bytesOf(other));
	}

	TEST(PipelineStateKey, BlendChangesBytesAndIsLengthPrefixed) {
		auto none = sampleKey();
		auto one = sampleKey();
		one.state.raster.blend = { {} };
		auto two = sampleKey();
		two.state.raster.blend = { {}, {} };
		EXPECT_NE(bytesOf(none), bytesOf(one));
		EXPECT_NE(bytesOf(one), bytesOf(two));

		auto blended = one;
		blended.state.raster.blend.front().srcColor = BlendFactor::eSrcAlpha;
		EXPECT_NE(bytesOf(one), bytesOf(blended));
	}

	TEST(PipelineStateKey, GoldenBytes) {
		const auto bytes = bytesOf(sampleKey());
		EXPECT_EQ(bytes.size(), 88uLL) << hexOf(bytes);
		EXPECT_EQ(diskHashOf(bytes), 146392392783856881uLL);
	}

	TEST(PipelineStateKey, KeyedEnumOrdinals) {
		/* changing any of these bumps accelToolchainVersion */
		EXPECT_EQ(static_cast<u32>(Tier::eBuild), 0uL);
		EXPECT_EQ(static_cast<u32>(Tier::eDev), 1uL);
		EXPECT_EQ(static_cast<u32>(Tier::eDeep), 2uL);
		EXPECT_EQ(sizeof(Tier), 1uLL);

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
		EXPECT_EQ(static_cast<u32>(TextureFormat::eUndefined), 0uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR8Unorm), 1uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR8G8Unorm), 2uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR8G8B8Unorm), 3uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR8G8B8A8Unorm), 4uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR8G8B8A8Srgb), 5uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eB8G8R8Unorm), 6uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eB8G8R8A8Unorm), 7uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR16Unorm), 8uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR16G16Unorm), 9uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR16G16B16Unorm), 10uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR16G16B16A16Unorm), 11uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR32Unorm), 12uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR32G32Unorm), 13uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR32G32B32Unorm), 14uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR32G32B32A32Unorm), 15uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR64Unorm), 16uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR64G64Unorm), 17uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR64G64B64Unorm), 18uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR64G64B64A64Unorm), 19uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR16Sfloat), 20uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR32Sfloat), 21uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR64Sfloat), 22uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR16G16Sfloat), 23uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR32G32Sfloat), 24uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR16G16B16Sfloat), 25uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR32G32B32Sfloat), 26uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR16G16B16A16Sfloat), 27uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR32G32B32A32Sfloat), 28uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eD16Unorm), 29uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eD32Sfloat), 30uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eS8Uint), 31uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eD16UnormS8Uint), 32uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eD24UnormS8Uint), 33uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eD32SfloatS8Uint), 34uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR16Uint), 35uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR16G16Uint), 36uL);
		EXPECT_EQ(static_cast<u32>(TextureFormat::eR32Uint), 37uL);
#pragma clang diagnostic pop

		EXPECT_EQ(static_cast<u32>(DepthCompareOp::eNever), 0x0uL);
		EXPECT_EQ(static_cast<u32>(DepthCompareOp::eLess), 0x1uL);
		EXPECT_EQ(static_cast<u32>(DepthCompareOp::eEqual), 0x2uL);
		EXPECT_EQ(static_cast<u32>(DepthCompareOp::eLessEqual), 0x3uL);
		EXPECT_EQ(static_cast<u32>(DepthCompareOp::eGreater), 0x4uL);
		EXPECT_EQ(static_cast<u32>(DepthCompareOp::eGreaterEqual), 0x6uL);
		EXPECT_EQ(static_cast<u32>(DepthCompareOp::eAlways), 0x7uL);

		EXPECT_EQ(static_cast<u32>(StencilCompareOp::eNever), 0x0uL);
		EXPECT_EQ(static_cast<u32>(StencilCompareOp::eAlways), 0x7uL);
		EXPECT_EQ(static_cast<u32>(StencilOp::eKeep), 0x0uL);
		EXPECT_EQ(static_cast<u32>(StencilOp::eReplace), 0x2uL);

		EXPECT_EQ(static_cast<u32>(hg::engine::accel::PrimitiveTopology::eTriangleList), 0x03uL);
		EXPECT_EQ(static_cast<u32>(hg::engine::accel::PrimitiveTopology::ePatchList), 0x0AuL);

		EXPECT_EQ(static_cast<u32>(FaceCulling::eNone), 0x0uL);
		EXPECT_EQ(static_cast<u32>(FaceCulling::eFront), 0x1uL);
		EXPECT_EQ(static_cast<u32>(FaceCulling::eBack), 0x2uL);
		EXPECT_EQ(static_cast<u32>(FaceCulling::eBackAndFront), 0x3uL);
		EXPECT_EQ(static_cast<u32>(FaceMode::eFill), 0x0uL);
		EXPECT_EQ(static_cast<u32>(FaceMode::eLine), 0x1uL);
		EXPECT_EQ(static_cast<u32>(FaceMode::ePoint), 0x2uL);
		EXPECT_EQ(static_cast<u32>(FaceWinding::eCcw), 0uL);
		EXPECT_EQ(static_cast<u32>(FaceWinding::eCw), 1uL);

		EXPECT_EQ(static_cast<u32>(BlendFactor::eZero), 0uL);
		EXPECT_EQ(static_cast<u32>(BlendFactor::eOne), 1uL);
		EXPECT_EQ(static_cast<u32>(BlendFactor::eSrcAlpha), 2uL);
		EXPECT_EQ(static_cast<u32>(BlendFactor::eOneMinusSrcAlpha), 3uL);
		EXPECT_EQ(static_cast<u32>(BlendOp::eAdd), 0uL);

		EXPECT_EQ(static_cast<u32>(PipelineKind::eGraphics), 0uL);
		EXPECT_EQ(static_cast<u32>(PipelineKind::eCompute), 1uL);
		EXPECT_EQ(static_cast<u32>(PipelineKind::eMesh), 2uL);
		EXPECT_EQ(static_cast<u32>(PipelineKind::eRaytracing), 3uL);

		/* declared widths are what reaches the disk bytes */
		EXPECT_EQ(sizeof(DepthCompareOp), 1uLL);
		EXPECT_EQ(sizeof(hg::engine::accel::PrimitiveTopology), 1uLL);
		EXPECT_EQ(sizeof(FaceWinding), 1uLL);
		EXPECT_EQ(sizeof(TextureFormat), 4uLL);
		EXPECT_EQ(accelToolchainVersion, 2uL);
	}

	TEST(PipelineStateKey, KeyOfMatchesCompose) {
		/* composeStages reports the key only when composePipelineIr cached the pipeline under it */
		EXPECT_FALSE(iblLutKeyBytes().empty());
	}

	/* child mode of the two-process check: prints the key bytes of the IBL LUT effect as hex on one line */
	TEST(PipelineStateKey, PrintIblKeyBytes) {
		if (std::getenv(childEnv) == nullptr) {
			GTEST_SKIP() << "child mode of CrossProcessKeyBytesMatch";
		}

		if (std::string_view { std::getenv(childEnv) } == "2") {
			composeOtherEffect();
		}

		std::cout << "KEYBYTES:" << hexOf(iblLutKeyBytes()) << ":END" << std::endl;
	}

	TEST(PipelineStateKey, CrossProcessKeyBytesMatch) {
		const auto exe = testExePath();
		#if defined(_WIN32)
		const auto pid = static_cast<u64>(::GetCurrentProcessId());
		#else
		const auto pid = static_cast<u64>(::getpid());
		#endif
		const auto out = std::filesystem::temp_directory_path() / std::format("hg-pipeline-key-child-{}.txt", pid);

		auto runChild = [&](const ptr<const char> mode_) -> String {
			std::filesystem::remove(out);
			setChildEnv(mode_);
			#if defined(_WIN32)
			_putenv_s("GTEST_SHARD_INDEX", "");
			_putenv_s("GTEST_TOTAL_SHARDS", "");
			#else
			unsetenv("GTEST_SHARD_INDEX");
			unsetenv("GTEST_TOTAL_SHARDS");
			#endif
			#if defined(_WIN32)
			// Note: narrow `std::system` reads the ANSI code page; the wide variant keeps non-ANSI paths intact.
			const auto command = std::format(
				L"\"\"{}\" --gtest_filter=PipelineStateKey.PrintIblKeyBytes --gtest_output= > \"{}\" 2>&1\"",
				exe.native(),
				out.native()
			);
			EXPECT_EQ(::_wsystem(command.c_str()), 0);
			#else
			const auto command = std::format(
				"\"\"{}\" --gtest_filter=PipelineStateKey.PrintIblKeyBytes --gtest_output= > \"{}\" 2>&1\"",
				exe.native(),
				out.native()
			);
			EXPECT_EQ(std::system(command.c_str()), 0) << command;
			#endif

			auto file = std::ifstream { out };
			auto text = std::stringstream {};
			text << file.rdbuf();
			const auto all = text.str();
			const auto begin = all.find("KEYBYTES:");
			const auto end = begin == std::string::npos ? std::string::npos : all.find(":END", begin);
			EXPECT_TRUE(begin != std::string::npos && end != std::string::npos) << all;
			if (begin == std::string::npos || end == std::string::npos) {
				return {};
			}

			return String { all.substr(begin + 9uLL, end - begin - 9uLL) };
		};

		/* the second child composes another effect first, so the two processes reach the key by different paths */
		const auto first = runChild("1");
		const auto second = runChild("2");
		setChildEnv(nullptr);
		std::filesystem::remove(out);

		EXPECT_FALSE(first.empty());
		EXPECT_EQ(first, second);
		EXPECT_EQ(first, hexOf(iblLutKeyBytes()));
	}
}
