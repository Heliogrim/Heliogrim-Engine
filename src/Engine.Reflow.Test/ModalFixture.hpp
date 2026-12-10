#pragma once

#include "RouterFixture.hpp"

namespace ReflowModule {
	class ModalFixture :
		public RouterFixture {
	public:
		// Lays out the modal hosts and centres them, a 40x40 modal covers (140, 100) to (180, 140).
		void settle() {
			tick(window);
			move(1.F, 1.F);
			tick(window);
			log.clear();
		}
	};
}
