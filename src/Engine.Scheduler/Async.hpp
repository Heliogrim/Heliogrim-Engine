#pragma once

#include <Engine.Common/Sal.hpp>

#include "Scheduler.hpp"
#include "Pipeline/Stage/StageIdentifier.hpp"

namespace hg::engine::scheduler {
	void delay(_In_ mref<non_owning_rptr<const task::TaskDelegate>> task_, const hg::u32 ticks_);

	void delay(_In_ mref<task::Task::function_type> fnc_, const hg::u32 ticks_);

	void exec(_In_ mref<non_owning_rptr<const task::TaskDelegate>> task_);

	void exec(_In_ mref<non_owning_rptr<const task::TaskDelegate>> task_, fiber::CancellationToken token_);

	void exec(_In_ mref<task::Task::function_type> fnc_);

	void execOnStage(
		_In_ mref<non_owning_rptr<const task::TaskDelegate>> task_,
		const non_owning_rptr<const Stage> stage_
	);

	void execOnStage(
		_In_ mref<non_owning_rptr<const task::TaskDelegate>> task_,
		cref<StageIdentifier> stage_
	);

	void execOnStage(
		_In_ mref<task::Task::function_type> fnc_,
		const non_owning_rptr<const Stage> stage_
	);

	void execOnStage(
		_In_ mref<task::Task::function_type> fnc_,
		cref<StageIdentifier> stage_
	);

	void execOnStages(
		_In_ mref<non_owning_rptr<const task::TaskDelegate>> task_,
		const non_owning_rptr<const Stage> begin_,
		const non_owning_rptr<const Stage> end_
	);

	void execOnStages(
		_In_ mref<non_owning_rptr<const task::TaskDelegate>> task_,
		cref<StageIdentifier> begin_,
		cref<StageIdentifier> end_
	);

	void execOnStages(
		_In_ mref<task::Task::function_type> task_,
		const non_owning_rptr<const Stage> begin_,
		const non_owning_rptr<const Stage> end_
	);

	void execOnStages(
		_In_ mref<task::Task::function_type> task_,
		cref<StageIdentifier> begin_,
		cref<StageIdentifier> end_
	);
}
