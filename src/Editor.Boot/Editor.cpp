import Editor.Action;
import Editor.Boot;
import Engine.Core;
import Engine.Reflow;
import Engine.Scheduler;

using namespace hg::editor;
using namespace hg::engine::core;
using namespace hg;

Editor::Editor(const non_owning_rptr<engine::Engine> engine_) :
	SubModule(engine_),
	_dependencies(
		{
			SubModuleDependency {
				.key = ActionDepKey,
				.order = SubModuleOrder::eSuccessor,
				.required = true
			},
			SubModuleDependency {
				.key = AssetsDepKey,
				.order = SubModuleOrder::eSuccessor,
				.required = true
			},
			SubModuleDependency {
				.key = engine::ReflowDepKey,
				.order = SubModuleOrder::eSuccessor,
				.required = true
			}
		}
	) {}

Editor::~Editor() = default;

DependencyKey Editor::moduleKey() const noexcept {
	return EditorDepKey;
}

cref<CompactSet<engine::core::SubModuleDependency>> Editor::dependencies() const noexcept {
	return _dependencies;
}

void Editor::setup() {}

void Editor::start() {
	boot::initRender();
	boot::initDefaultAssets();
	boot::initAssets();

	// shortcut: boot generates and builds the scene between frames,
	// goes away when the editor opens levels through one path
	engine::Scheduler::get()->getCompositePipeline()->runBetweenFrames(
		[] {
			boot::initEditorUniverse();
			boot::initPrimaryUniverse();
		}
	);
}

void Editor::stop() {}

void Editor::destroy() {}
