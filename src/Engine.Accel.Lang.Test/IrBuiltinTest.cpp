#include "pch.h"

/**/

#include "IrSpirvText.hpp"
#include "IrWording.hpp"

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel::lang;
using namespace hg;

namespace AccelLang {
	namespace {
		[[nodiscard]] Opt<String> noIncludes(StringView) {
			return None;
		}

		[[nodiscard]] String errorOf(StringView source_, EntryKind entry_) {
			auto res = parseModule("M", source_, entry_, ModuleResolver { noIncludes });
			if (not res.has_value() && not res.error().empty()) {
				AccelLang::expectWording(res.error().front());
			}
			return res.has_value() || res.error().empty() ? String {} : res.error().front().message();
		}

		[[nodiscard]] bool parses(StringView source_, EntryKind entry_ = EntryKind::eFragment) {
			auto res = parseModule("M", source_, entry_, ModuleResolver { noIncludes });
			EXPECT_TRUE(res.has_value()) << (res.has_value() || res.error().empty() ? "" : res.error().front().message());
			return res.has_value();
		}
	}

	TEST(BuiltinTest, ClampFamilyAcceptsVectorAndScalar) {
		EXPECT_TRUE(
			parses(
				"fn main() {\n\tlet v = f32vec3(1.0);\n\tlet a = clamp(v, f32vec3(0.0), f32vec3(1.0));\n\tlet b = clamp(v, 0.0, 1.0);\n\tlet c = clamp(0.5, 0.0, 1.0);\n}\n"
			)
		);
	}

	TEST(BuiltinTest, DotReturnsScalar) {
		auto res = parseModule(
			"M",
			"fn main() {\n\tlet v = f32vec3(1.0);\n\tlet d = dot(v, v);\n}\n",
			EntryKind::eFragment,
			ModuleResolver { noIncludes }
		);
		ASSERT_TRUE(res.has_value());
		for (const auto& stmt : res->stmts) {
			if (stmt.kind == StmtKind::eDeclareLocal && stmt.name == "d") {
				EXPECT_EQ(describeType(res->types, stmt.type), "f32");
			}
		}
	}

	TEST(BuiltinTest, DerivativeInVertexIsDiagnostic) {
		EXPECT_EQ(
			errorOf("fn main() {\n\tlet a = dFdx(1.0);\n}\n", EntryKind::eVertex),
			"'dFdx' is not available in vertex stages"
		);
	}

	TEST(BuiltinTest, SharedMemoryBarrierInTessControlIsDiagnostic) {
		EXPECT_EQ(
			errorOf("@tess_ctrl (output_vertices = 3)\nfn main() {\n\tmemory_barrier_shared();\n}\n", EntryKind::eTessCtrl),
			"'memory_barrier_shared' is not available in tessellation control stages"
		);
	}

	TEST(BuiltinTest, WritingPositionInFragmentIsDiagnostic) {
		EXPECT_FALSE(errorOf("fn main() {\n\tposition = f32vec4(0.0);\n}\n", EntryKind::eFragment).empty());
		EXPECT_FALSE(errorOf("fn main() {\n\tfrag_coord = f32vec4(0.0);\n}\n", EntryKind::eFragment).empty());
	}

	TEST(BuiltinTest, Mat3FromMat4) {
		EXPECT_TRUE(
			parses(
				"fn main() {\n\tlet m = f32mat4(1.0);\n\tlet n = f32mat3(m);\n\tlet c = f32mat3(f32vec3(1.0), f32vec3(2.0), f32vec3(3.0));\n}\n"
			)
		);
	}

	TEST(BuiltinTest, MatrixScalarListConstructor) {
		EXPECT_TRUE(parses("fn main() {\n\tlet m = f32mat2(1.0, 0.0, 0.0, 1.0);\n}\n"));
		EXPECT_FALSE(errorOf("fn main() {\n\tlet m = f32mat2(1.0, 0.0, 0.0);\n}\n", EntryKind::eFragment).empty());
	}

	TEST(BuiltinTest, MatrixNonNumericScalarIsDiagnostic) {
		EXPECT_FALSE(errorOf("fn main() {\n\tlet m = f32mat3(true);\n}\n", EntryKind::eFragment).empty());
		EXPECT_FALSE(errorOf("fn main() {\n\tlet m = f32mat2(true, false, true, false);\n}\n", EntryKind::eFragment).empty());
	}

	TEST(BuiltinTest, LibraryWithoutMainSkipsStageCheck) {
		const auto source = "fn Lib() {\n\tposition = f32vec4(0.0);\n}\n";
		auto res = parseModule("M", source, EntryKind::eFragment, ModuleResolver { noIncludes });
		ASSERT_TRUE(res.has_value());
		EXPECT_FALSE(checkStageValidity(*res, EntryKind::eFragment).empty());
		EXPECT_TRUE(checkStageValidity(*res, EntryKind::eVertex).empty());
	}

	TEST(BuiltinTest, LibrarySharedMemoryBarrierIsOnlyValidInCompute) {
		const auto source = "fn Sync() {\n\tbarrier();\n\tmemory_barrier_shared();\n}\n";
		auto res = parseModule("M", source, EntryKind::eTessCtrl, ModuleResolver { noIncludes });
		ASSERT_TRUE(res.has_value());

		const auto control = checkStageValidity(*res, EntryKind::eTessCtrl);
		ASSERT_EQ(control.size(), 1uz);
		EXPECT_EQ(control.front().message(), "'memory_barrier_shared' is not available in tessellation control stages");
		EXPECT_TRUE(checkStageValidity(*res, EntryKind::eCompute).empty());
	}

	namespace {
		constexpr auto texturePrelude =
			"@input (mode = bind, id = \"t2\", class = texture) texture2d t2;\n"
			"@input (mode = bind, id = \"tc\", class = texture) texturecube tc;\n"
			"@input (mode = bind, id = \"smp\", class = sampler) sampler smp;\n"
			"@input (mode = forward, id = \"uv\") f32vec2 uv;\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n";

		[[nodiscard]] Diagnostics warningsOf(String body_) {
			auto res = parseModule("M", String { texturePrelude } + body_, EntryKind::eFragment, ModuleResolver { noIncludes });
			EXPECT_TRUE(res.has_value()) << (res.has_value() || res.error().empty() ? "" : res.error().front().message());
			for (const auto& w : res.has_value() ? res->warnings : Diagnostics {}) {
				AccelLang::expectWording(w);
			}
			return res.has_value() ? res->warnings : Diagnostics {};
		}
	}

	TEST(BuiltinTest, TextureSizeOnCubeIsS32Vec2) {
		auto res = parseModule(
			"M",
			String { texturePrelude } + "fn main() {\n\tlet n = texture_size(tc, smp, 0);\n\tcolor = f32vec4(0.0);\n}\n",
			EntryKind::eFragment,
			ModuleResolver { noIncludes }
		);
		ASSERT_TRUE(res.has_value());
		auto seen = false;
		for (const auto& stmt : res->stmts) {
			if (stmt.kind == StmtKind::eDeclareLocal && stmt.name == "n") {
				EXPECT_EQ(describeType(res->types, stmt.type), "s32vec2");
				seen = true;
			}
		}
		EXPECT_TRUE(seen);
	}

	TEST(BuiltinTest, SampleSparseNeedsMutRef) {
		EXPECT_TRUE(
			parses(String { texturePrelude } +
				"fn main() {\n\tlet texel = f32vec4(0.0);\n\tlet r = sample_sparse(t2, smp, uv, texel);\n\tcolor = texel;\n}\n")
		);
		EXPECT_FALSE(
			errorOf(String { texturePrelude } +
				"fn main() {\n\tconst texel = f32vec4(0.0);\n\tlet r = sample_sparse(t2, smp, uv, texel);\n\tcolor = texel;\n}\n", EntryKind
				::eFragment).empty()
		);
		EXPECT_FALSE(
			errorOf(String { texturePrelude } +
				"fn main() {\n\tlet r = sample_sparse(t2, smp, uv, f32vec4(0.0));\n\tcolor = f32vec4(0.0);\n}\n", EntryKind::eFragment).
			empty()
		);
	}

	TEST(BuiltinTest, ImplicitLodSampleUnderDivergenceWarns) {
		const auto warnings = warningsOf(
			"fn shadowReprojectFilter(p: f32vec2) -> f32vec4 {\n\treturn sample(t2, smp, p);\n}\n"
			"fn main() {\n\tcolor = f32vec4(0.0);\n\tif (uv.x > 0.5) {\n\t\tcolor = shadowReprojectFilter(uv);\n\t}\n}\n"
		);
		ASSERT_EQ(warnings.size(), 1uz);
		EXPECT_EQ(warnings.front().severity(), Severity::eWarning);
		EXPECT_EQ(
			warnings.front().message(),
			"'sample' picks its detail level automatically under a condition that can differ between invocations (via shadowReprojectFilter)"
		);

		const auto direct = warningsOf(
			"fn main() {\n\tcolor = f32vec4(0.0);\n\tif (uv.x > 0.5) {\n\t\tcolor = sample(t2, smp, uv);\n\t}\n}\n"
		);
		ASSERT_EQ(direct.size(), 1uz);
		EXPECT_EQ(
			direct.front().message(),
			"'sample' picks its detail level automatically under a condition that can differ between invocations"
		);
	}

	TEST(BuiltinTest, ImplicitLodSampleUnderViewIndexWarns) {
		const auto warnings = warningsOf(
			"fn main() {\n\tcolor = f32vec4(0.0);\n\tif (view_index > 0) {\n\t\tcolor = sample(t2, smp, uv);\n\t}\n}\n"
		);
		ASSERT_EQ(warnings.size(), 1uz);
		EXPECT_EQ(
			warnings.front().message(),
			"'sample' picks its detail level automatically under a condition that can differ between invocations"
		);
	}

	TEST(BuiltinTest, SampleLodUnderDivergenceIsSilent) {
		EXPECT_TRUE(
			warningsOf("fn main() {\n\tcolor = f32vec4(0.0);\n\tif (uv.x > 0.5) {\n\t\tcolor = sample_lod(t2, smp, uv, 0.0);\n\t}\n}\n").
			empty()
		);
	}

	TEST(BuiltinTest, SampleUnderUniformLoopIsSilent) {
		EXPECT_TRUE(
			warningsOf("fn main() {\n\tcolor = f32vec4(0.0);\n\tfor (let i = 0; i < 4; ++i) {\n\t\tcolor += sample(t2, smp, uv);\n\t}\n}\n")
			.empty()
		);
	}

	TEST(BuiltinTest, UserFunctionShadowsBuiltin) {
		EXPECT_TRUE(parses("fn dot(a: f32, b: f32) -> f32 {\n\treturn a;\n}\nfn main() {\n\tlet d = dot(1.0, 2.0);\n}\n"));
		auto res = parseModule(
			"M",
			"fn dot(a: f32, b: f32) -> f32 {\n\treturn a;\n}\nfn main() {\n\tlet d = dot(1.0, 2.0);\n}\n",
			EntryKind::eFragment,
			ModuleResolver { noIncludes }
		);
		ASSERT_TRUE(res.has_value());
		for (const auto& e : res->exprs) {
			EXPECT_NE(e.kind, ExprKind::eBuiltin);
		}
	}

	TEST(BuiltinTest, InverseAndTransposeKeepMatrixShape) {
		auto res = parseModule(
			"M",
			"fn main() {\n\tlet m = f32mat4(1.0);\n\tlet i = inverse(m);\n\tlet t = transpose(f32mat3(m));\n\tlet c = inverse(m)[3].xyz;\n}\n",
			EntryKind::eFragment,
			ModuleResolver { noIncludes }
		);
		ASSERT_TRUE(res.has_value()) << res.error().front().message();
		for (const auto& stmt : res->stmts) {
			if (stmt.kind != StmtKind::eDeclareLocal) {
				continue;
			}
			if (stmt.name == "i") {
				EXPECT_EQ(describeType(res->types, stmt.type), "f32mat4");
			} else if (stmt.name == "t") {
				EXPECT_EQ(describeType(res->types, stmt.type), "f32mat3");
			} else if (stmt.name == "c") {
				EXPECT_EQ(describeType(res->types, stmt.type), "f32vec3");
			}
		}
	}

	TEST(BuiltinTest, InverseAndTransposeOfNonMatrixIsDiagnostic) {
		const auto inverseMessage = errorOf("fn main() {\n\tlet v = inverse(f32vec3(1.0));\n}\n", EntryKind::eFragment);
		EXPECT_TRUE(inverseMessage.contains("'inverse'")) << inverseMessage;
		const auto transposeMessage = errorOf("fn main() {\n\tlet v = transpose(1.0);\n}\n", EntryKind::eFragment);
		EXPECT_TRUE(transposeMessage.contains("'transpose'")) << transposeMessage;
	}

	TEST(BuiltinTest, VertexIndicesSelectFromConstArray) {
		EXPECT_TRUE(
			parses(
				"const P: f32vec2[3] = f32vec2[3](f32vec2(-0.5, 0.5), f32vec2(0.5, 0.5), f32vec2(0.0, -0.5));\n"
				"fn main() {\n"
				"\tlet c = f32vec2(0.0);\n"
				"\tif (vertex_index == 0) {\n\t\tc = P[vertex_index];\n\t}\n"
				"\tposition = f32vec4(c, f32(instance_index), 1.0);\n"
				"}\n",
				EntryKind::eVertex
			)
		);
	}

	TEST(BuiltinTest, WritingVertexIndexIsDiagnostic) {
		const auto message = errorOf("fn main() {\n\tvertex_index = 1;\n}\n", EntryKind::eVertex);
		EXPECT_TRUE(message.contains("cannot assign to read-only builtin 'vertex_index'")) << message;
	}

	TEST(BuiltinTest, CubeSampleNeedsDirection) {
		const String bindings =
			"@input (mode = bind, id = \"tc\", class = texture) texturecube tc;\n"
			"@input (mode = bind, id = \"smp\", class = sampler) sampler smp;\n";
		EXPECT_TRUE(parses(bindings + "fn main() {\n\tlet c = sample(tc, smp, f32vec3(0.0, 0.0, 1.0));\n}\n"));
		const auto message = errorOf(bindings + "fn main() {\n\tlet c = sample(tc, smp, f32vec2(0.0));\n}\n", EntryKind::eFragment);
		EXPECT_TRUE(message.contains("'sample'")) << message;
	}

	TEST(BuiltinTest, CameraRelativeReturnsF32Vec3) {
		auto res = parseModule(
			"M",
			"fn main() {\n\tlet r = cameraRelative(s32vec3(1), f32vec3(1.0), s32vec3(0), f32vec3(0.0), 256.0);\n}\n",
			EntryKind::eFragment,
			ModuleResolver { noIncludes }
		);
		ASSERT_TRUE(res.has_value());
		auto seen = false;
		for (const auto& stmt : res->stmts) {
			if (stmt.kind == StmtKind::eDeclareLocal && stmt.name == "r") {
				EXPECT_EQ(describeType(res->types, stmt.type), "f32vec3");
				seen = true;
			}
		}
		EXPECT_TRUE(seen);
	}

	TEST(BuiltinTest, CameraRelativeRejectsWrongArguments) {
		for (const auto* args : {
			"f32vec3(1.0), f32vec3(1.0), s32vec3(0), f32vec3(0.0), 256.0",
			"u32vec3(1u), f32vec3(1.0), s32vec3(0), f32vec3(0.0), 256.0",
			"s32vec3(1), f32vec2(1.0), s32vec3(0), f32vec3(0.0), 256.0",
			"s32vec3(1), f32vec3(1.0), s32vec3(0), f32vec3(0.0), f32vec3(256.0)",
			"s32vec3(1), f32vec3(1.0), s32vec3(0), f32vec3(0.0)"
		}) {
			const auto source = String { "fn main() {\n\tlet r = cameraRelative(" } + args + ");\n}\n";
			const auto message = errorOf(source, EntryKind::eFragment);
			EXPECT_TRUE(message.contains("'cameraRelative'")) << args << ": " << message;
		}
	}

	TEST(BuiltinTest, CameraRelativeSubtractsCellsAsIntegers) {
		const auto source =
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"fn main() {\n"
			"\tlet cell = s32vec3(s32(frag_coord.x));\n"
			"\tlet cam = s32vec3(s32(frag_coord.y));\n"
			"\tlet offset = frag_coord.xyz;\n"
			"\tlet camOffset = frag_coord.zyx;\n"
			"\tlet size = frag_coord.w;\n"
			"\tcolor = f32vec4(cameraRelative(cell, offset, cam, camOffset, size), 1.0);\n"
			"}\n";
		auto res = parseModule("M", source, EntryKind::eFragment, ModuleResolver { noIncludes });
		ASSERT_TRUE(res.has_value()) << (res.error().empty() ? "" : res.error().front().message());

		const auto text = AccelLang::spirvTextOf(*res);
		// The id of the one instruction that reads `<id> = <instruction_>`, empty without one.
		const auto idOf = [&text](const String& instruction_) {
			const auto end = text.find(" = " + instruction_ + "\n");
			if (end == String::npos) {
				return String {};
			}

			const auto begin = text.rfind('\n', end) + 1uz;
			return text.substr(begin, end - begin);
		};

		const auto delta = idOf("OpISub %v3int " + idOf("OpLoad %v3int %cell") + " " + idOf("OpLoad %v3int %cam"));
		ASSERT_FALSE(delta.empty()) << text;
		const auto cells = idOf("OpConvertSToF %v3float " + delta);
		ASSERT_FALSE(cells.empty()) << text;
		const auto scaled = idOf("OpVectorTimesScalar %v3float " + cells + " " + idOf("OpLoad %float %size"));
		ASSERT_FALSE(scaled.empty()) << text;
		const auto offsets = idOf(
			"OpFSub %v3float " + idOf("OpLoad %v3float %offset") + " " + idOf("OpLoad %v3float %camOffset")
		);
		ASSERT_FALSE(offsets.empty()) << text;
		EXPECT_FALSE(idOf("OpFAdd %v3float " + scaled + " " + offsets).empty()) << text;
	}

	TEST(BuiltinTest, MinMaxNestOverEveryArgument) {
		constexpr std::array<std::array<const char*, 3>, 6> types {
			{
				{ "frag_coord.x", "%float", "F" },
				{ "frag_coord.xyz", "%v3float", "F" },
				{ "s32(frag_coord.x)", "%int", "S" },
				{ "s32vec3(s32(frag_coord.x))", "%v3int", "S" },
				{ "u32(frag_coord.x)", "%uint", "U" },
				{ "u32vec3(u32(frag_coord.x))", "%v3uint", "U" }
			}
		};
		constexpr std::array<const char*, 4> names { "a", "b", "c", "d" };

		for (const auto& [init, type, prefix] : types) {
			for (const auto& [function, instruction] : { std::pair { "min", "Min" }, std::pair { "max", "Max" } }) {
				for (const auto count : { 3uz, 4uz }) {
					String locals {};
					String args {};
					for (const auto* name : names | std::views::take(count)) {
						locals += String { "\tlet " } + name + " = " + init + ";\n";
						args += String { args.empty() ? "" : ", " } + name;
					}

					const auto source = "fn main() {\n" + locals + "\tlet r = " + function + "(" + args + ");\n}\n";
					SCOPED_TRACE(source);
					auto res = parseModule("M", source, EntryKind::eFragment, ModuleResolver { noIncludes });
					ASSERT_TRUE(res.has_value()) << (res.error().empty() ? "" : res.error().front().message());

					const auto text = AccelLang::spirvTextOf(*res);
					const auto load = [&](const String& name_) {
						return resultOf(text, String { "OpLoad " } + type + " %" + name_ + "\n");
					};
					const auto glsl = resultOf(text, "OpExtInstImport \"GLSL.std.450\"\n");
					const auto call = String { "OpExtInst " } + type + " " + glsl + " " + prefix + instruction + " ";

					auto nested = load(names.front());
					for (const auto* name : names | std::views::take(count) | std::views::drop(1)) {
						nested = resultOf(text, call + nested + " " + load(name) + "\n");
					}
					EXPECT_TRUE(text.contains("OpStore %r " + nested + "\n")) << text;
				}
			}
		}
	}

	TEST(BuiltinTest, MinMaxRejectWrongCountAndMixedTypes) {
		for (const auto* function : { "min", "max" }) {
			for (const auto* args : { "f", "f, f, f, f, f", "v, f, f", "f, f, v", "f, i, f", "i, i, u", "u, u, u, i", "v" }) {
				const auto source = String { "fn main() {\n\tlet f = frag_coord.x;\n\tlet v = frag_coord.xyz;\n" } +
					"\tlet i = s32(f);\n\tlet u = u32(f);\n\tlet r = " + function + "(" + args + ");\n}\n";
				const auto message = errorOf(source, EntryKind::eFragment);
				EXPECT_TRUE(message.contains(String { "no overload of '" } + function + "' accepts (")) << args << ": " << message;
			}
		}
	}

	TEST(IrBuiltinTest, EveryBuiltinHasSpirvForm) {
		ASSERT_EQ(std::size(builtinFunctionSpirv), std::size(builtinFunctions));
		for (size_t i = 0uz; i < std::size(builtinFunctions); ++i) {
			EXPECT_EQ(builtinFunctionSpirv[i].name, builtinFunctions[i].name) << i;
			EXPECT_TRUE(
				builtinFunctionSpirv[i].form.kind == SpirvFormKind::eLower || builtinFunctionSpirv[i].form.code > 0u
			) << builtinFunctions[i].name;
		}
		ASSERT_EQ(std::size(builtinVariableSpirv), std::size(builtinVariables));
		for (size_t i = 0uz; i < std::size(builtinVariables); ++i) {
			EXPECT_EQ(builtinVariableSpirv[i].name, builtinVariables[i].name) << i;
		}
	}
}
