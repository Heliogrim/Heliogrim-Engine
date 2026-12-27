#pragma once

#include "TableMirror.hpp"
#include "../API/__vkFwd.hpp"
#include "../Buffer/BufferRegion.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::graphics {
	/** One frame's work on one table; a pass records copy and fill, a later one the regions. */
	struct TableUpload {
		VkBuffer buffer = nullptr;
		u64 size = 0uLL;
		u64 generation = 0uLL;

		// Copied to offset 0 of `buffer`; null without growth of uploaded content.
		VkBuffer source = nullptr;
		u64 copySize = 0uLL;
		u64 fillSize = 0uLL;

		Vector<BufferRegion> regions;
		Vector<_::byte> bytes;

		/** The take held this batch back, the changes stay for the next one. */
		bool skipped = false;
	};

	using TableUploads = Vector<TableUpload>;

	template <typename Record_>
	void takeRunsInto(ref<TableUpload> upload_, ref<TableMirror<Record_>> mirror_) {
		auto runs = mirror_.takeRuns();
		upload_.regions = std::move(runs.regions);
		upload_.bytes = std::move(runs.bytes);
	}

	template <typename Record_>
	void requeueRuns(ref<TableMirror<Record_>> mirror_, ref<const TableUpload> upload_) {
		mirror_.requeueRegions(upload_.regions);
	}
}
