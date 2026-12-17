#pragma once

#include "Watcher.hpp"
#include "../FileTypeId.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Filesystem;
#endif

namespace hg::engine::res {
	class Indexer {
	public:
		using value_type = Indexer;
		using reference_type = ref<value_type>;
		using const_reference_type = cref<value_type>;

	public:
		Indexer() noexcept;

		~Indexer() noexcept;

	public:
		/**
		 * Tidies this
		 */
		void tidy();

	private:
		Vector<::hg::fs::File> _roots;

	public:
		/**
		 * Adds a file as root node to indexer
		 *
		 * @param  root_ The root.
		 */
		void addRoot(cref<::hg::fs::File> root_) noexcept;

		/**
		 * Removes a file used as root from indexer
		 *
		 * @param  root_ The root.
		 *
		 * @returns True if it succeeds, false if it fails.
		 */
		bool removeRoot(cref<::hg::fs::File> root_) noexcept;

	public:
		/**
		 * Scans the given root to index files
		 *
		 * @param  root_ The root to scan.
		 */
		void scan(cref<::hg::fs::File> root_);

		/**
		 * Scans the stored list of roots to index files
		 */
		void scan();

	private:
		Vector<ptr<Watcher>> _watcher;

	public:
		/**
		 * Watches the given file for any changes
		 *
		 * @param  root_ The root.
		 */
		void watch(cref<::hg::fs::File> root_);

		/**
		 * Watches the stored list of roots for any changes
		 */
		void watch();

	private:
		std::vector<std::function<bool(cref<::hg::fs::File>)>> _callbacks;
		CompactSet<::hg::fs::File> _ack;

	public:
		void on(cref<std::function<bool(cref<::hg::fs::File> file_)>> callback_);

		void on(mref<std::function<bool(cref<::hg::fs::File> file_)>> callback_);

	private:
		/**
		 * Indexes the given file
		 *
		 * @param  file_ The file.
		 */
		void reindex(cref<::hg::fs::File> file_);

		/**
		 * Removes the indexing for the given file
		 *
		 * @param  file_ The file.
		 */
		void removeIndex(cref<::hg::fs::File> file_);
	};
}
