#pragma once

/* Macros live in their own header: the module generator hoists any header with a `#define` ahead of the imports. */
#define HG_RCMD_VISIT_CASE(I) \
	if constexpr (I < CommandSet::size) { \
		return std::forward<Fn_>(fn_)(static_cast<const CommandSet::at<(I < CommandSet::size ? I : 0)>&>(cmd_)); \
	} \
	std::unreachable();

#define HG_RCMD_VISIT_SWITCH \
	switch (cmd_.kind) { \
		case 0: HG_RCMD_VISIT_CASE(0) \
		case 1: HG_RCMD_VISIT_CASE(1) \
		case 2: HG_RCMD_VISIT_CASE(2) \
		case 3: HG_RCMD_VISIT_CASE(3) \
		case 4: HG_RCMD_VISIT_CASE(4) \
		case 5: HG_RCMD_VISIT_CASE(5) \
		case 6: HG_RCMD_VISIT_CASE(6) \
		case 7: HG_RCMD_VISIT_CASE(7) \
		case 8: HG_RCMD_VISIT_CASE(8) \
		case 9: HG_RCMD_VISIT_CASE(9) \
		case 10: HG_RCMD_VISIT_CASE(10) \
		case 11: HG_RCMD_VISIT_CASE(11) \
		case 12: HG_RCMD_VISIT_CASE(12) \
		case 13: HG_RCMD_VISIT_CASE(13) \
		case 14: HG_RCMD_VISIT_CASE(14) \
		case 15: HG_RCMD_VISIT_CASE(15) \
		case 16: HG_RCMD_VISIT_CASE(16) \
		case 17: HG_RCMD_VISIT_CASE(17) \
		case 18: HG_RCMD_VISIT_CASE(18) \
		case 19: HG_RCMD_VISIT_CASE(19) \
		case 20: HG_RCMD_VISIT_CASE(20) \
		case 21: HG_RCMD_VISIT_CASE(21) \
		case 22: HG_RCMD_VISIT_CASE(22) \
		case 23: HG_RCMD_VISIT_CASE(23) \
		case 24: HG_RCMD_VISIT_CASE(24) \
		case 25: HG_RCMD_VISIT_CASE(25) \
		case 26: HG_RCMD_VISIT_CASE(26) \
		case 27: HG_RCMD_VISIT_CASE(27) \
		case 28: HG_RCMD_VISIT_CASE(28) \
		case 29: HG_RCMD_VISIT_CASE(29) \
		case 30: HG_RCMD_VISIT_CASE(30) \
		case 31: HG_RCMD_VISIT_CASE(31) \
		case 32: HG_RCMD_VISIT_CASE(32) \
		case 33: HG_RCMD_VISIT_CASE(33) \
		case 34: HG_RCMD_VISIT_CASE(34) \
		case 35: HG_RCMD_VISIT_CASE(35) \
		case 36: HG_RCMD_VISIT_CASE(36) \
		case 37: HG_RCMD_VISIT_CASE(37) \
		case 38: HG_RCMD_VISIT_CASE(38) \
		case 39: HG_RCMD_VISIT_CASE(39) \
		case 40: HG_RCMD_VISIT_CASE(40) \
		case 41: HG_RCMD_VISIT_CASE(41) \
		case 42: HG_RCMD_VISIT_CASE(42) \
		case 43: HG_RCMD_VISIT_CASE(43) \
		default: std::unreachable(); \
	}
