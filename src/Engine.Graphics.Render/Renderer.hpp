#pragma once

#include <Engine.Common/Sal.hpp>

#include "InjectGraphRegistry.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph.Legacy;
#endif

/* Local forward declaration: Engine.Graphics.Loader/Cache/__fwd.hpp cannot sit in the module's global fragment and lower bundles include this header textually. */
namespace hg::engine::graphics::cache {
	class GlobalCacheCtrl;
}

namespace hg::engine::render::legacy {
	class Renderer {
	public:
		using this_type = Renderer;

	protected:
		Renderer() noexcept;

	public:
		Renderer(
			mref<Guid> guid_,
			mref<string> name_,
			mref<uptr<graph::legacy::CompileGraph>> compileGraph_,
			mref<smr<InjectGraphRegistry>> injectionRegistry_,
			/**/
			mref<nmpt<graphics::cache::GlobalCacheCtrl>> globalCache_,
			mref<nmpt<graphics::memory::GlobalPooledAllocator>> globalGraphicsAllocator_
		) noexcept;

		virtual ~Renderer();

	private:
		Guid _guid;
		string _name;

		smr<graph::legacy::CompileGraph> _compileGraph;
		smr<InjectGraphRegistry> _injectReg;

	private:
		nmpt<graphics::cache::GlobalCacheCtrl> _globalCache;
		nmpt<graphics::memory::GlobalPooledAllocator> _globalGraphicsAlloc;

	private:
		[[nodiscard]] virtual uptr<graph::legacy::RuntimeGraph> makeDefaultRuntimeGraph() const;

	public:
		[[nodiscard]] _Success_(return != nullptr) virtual uptr<class RenderPass> allocate() const;

		[[nodiscard]] virtual std::pair<uptr<RenderPass>, bool> reallocate(
			mref<uptr<RenderPass>> pass_
		) const;

		virtual void free(mref<uptr<RenderPass>> pass_) const;

	private:
		[[nodiscard]] virtual uptr<RenderPass> updateIncremental(
			mref<uptr<RenderPass>> pass_
		) const;

	public:
		// TODO: Check whether we need this member function, cause we only delegate to internal incremental update
		[[nodiscard]] virtual uptr<RenderPass> update(mref<uptr<RenderPass>> pass_) const;
	};
}
