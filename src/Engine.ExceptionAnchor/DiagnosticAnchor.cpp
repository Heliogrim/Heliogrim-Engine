#include "ExceptionAnchor.hpp"

import Engine.Common;
import Engine.Diagnostics;
import std;
import tl.expected;

/* `Diagnostic` copies through a function of its bundle, so `link_exception_anchor` adds this object only beside Engine.Diagnostics. */

template void hg::engine::describe(const tl::bad_expected_access<hg::engine::diag::Diagnostic>&);
template void hg::engine::describe(const tl::bad_expected_access<hg::Vector<hg::engine::diag::Diagnostic>>&);
