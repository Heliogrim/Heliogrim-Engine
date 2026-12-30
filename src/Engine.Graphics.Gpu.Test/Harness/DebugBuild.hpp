#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Env;
#endif

namespace hg::test::gpu {
	inline constexpr auto debugBuild = env::check<env::EnvProps::eIsCompileDebug>();
	inline constexpr auto debugRefusal = "not measured: Debug build, build RelWithDebInfo to run the benchmarks";
}
