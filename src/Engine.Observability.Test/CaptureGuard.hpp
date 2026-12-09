#pragma once

import std;
import Engine.Common;
import Engine.Observability;

namespace hg::test {
	using namespace hg::engine::obs;
	using namespace hg;

	namespace {
		struct CaptureGuard {
			explicit CaptureGuard(const u32 workers_) {
				shutdownObservability();
				initObservability(workers_, 4096u);
				(void)drain();
			}

			~CaptureGuard() {
				try {
					std::ignore = stopCapture();
				} catch (...) {}
				shutdownObservability();
			}

			/* `dropped_` receives the records lost per ring since the previous drain. */
			static Vector<std::pair<u32, Record>> drain(ptr<Vector<u64>> dropped_ = nullptr) {
				Vector<std::pair<u32, Record>> all {};
				std::array<Record, 4096> out {};
				auto index = 0u;
				for (auto& ring : rings()) {
					u64 dropped = 0uL;
					for (auto n = ring.drain(out, dropped);; n = ring.drain(out, dropped)) {
						for (auto i = 0uz; i < n; ++i) {
							all.emplace_back(index, out[i]);
						}
						if (n < out.size()) {
							break;
						}
					}
					if (dropped_ != nullptr) {
						dropped_->push_back(dropped);
					}
					++index;
				}
				return all;
			}
		};
	}
}
