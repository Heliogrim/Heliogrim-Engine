#pragma once

#include <Engine.Common/Sal.hpp>

#include "TaskCtrl.hpp"
#include "TaskType.hpp"
#include "../Lane.hpp"
#include "../Fiber/Cancellation.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::scheduler {
	struct BoostCell;
}

namespace hg::engine::scheduler::fiber {
	struct Fiber;
}

namespace hg::engine::scheduler::task {
	/**
	 * ! Important !
	 *
	 * A Task of any [type] with any [lane] should be allocated on a dense head block of tasks to improve cache delay
	 * A Task of any [type] should be based on internal type [TaskDelegate]
	 * A Task will be invoked directly without a type check or via [TaskDelegate] and is downcast internally
	 */

	class TaskDelegate {
	public:
		using this_type = TaskDelegate;

	protected:
		/**
		 * Constructor
		 *
		 * @param  type_ The type.
		 * @param  lane_ The lane.
		 */
		TaskDelegate(const TaskType type_, const Lane lane_) noexcept;

	public:
		TaskDelegate(const TaskDelegate&) = delete;

		TaskDelegate(TaskDelegate&&) noexcept = delete;

		/**
		 * Destructor
		 */
		~TaskDelegate() = default;

	public:
		ref<TaskDelegate> operator=(cref<TaskDelegate>) = delete;

		ref<TaskDelegate> operator=(mref<TaskDelegate>) = delete;

	public:
		/**
		 * Will downcast to the concrete type and execute via static cast
		 */
		void delegate() const;

	protected:
		/**
		 * Type definition of the task
		 */

		/** The type */
		const TaskType _type;

		/** The lane */
		Lane _lane;

	public:
		/** When the schedule last queued this task; stamped by Schedule::push for Frame tasks only. */
		mutable std::chrono::steady_clock::time_point queuedAt {};

		/** The cell of the last Schedule::pushBoostable of this task; promote erases an entry only under its own cell. */
		mutable ptr<BoostCell> boostCell = nullptr;

	public:
		/**
		 * Gets the type
		 *
		 * @returns A TaskType.
		 */
		[[nodiscard]] TaskType type() const noexcept;

		/**
		 * Gets the lane
		 *
		 * @returns A Lane.
		 */
		[[nodiscard]] Lane lane() const noexcept;

		[[nodiscard]] ref<Lane> lane() noexcept;

	protected:
		/**
		 * Execution state of the task
		 */

		/** The fiber */
		ptr<fiber::Fiber> _fiber;

	public:
		/**
		 * Gets the fiber
		 *
		 * @returns A ptr&lt;fiber::Fiber&gt;
		 */
		[[nodiscard]] ptr<fiber::Fiber> fiber() const noexcept;

		/**
		 * Gets the fiber
		 *
		 * @returns A ref&lt;ptr&lt;fiber::Fiber&gt;&gt;
		 */
		[[nodiscard]] ref<ptr<fiber::Fiber>> fiber() noexcept;

	private:
		ptr<TaskCtrl> _ctrl;

	public:
		[[nodiscard]] ptr<TaskCtrl> ctrl() const noexcept;

		[[nodiscard]] ref<ptr<TaskCtrl>> ctrl() noexcept;

	private:
		fiber::CancellationToken _cancellation;

	public:
		[[nodiscard]] ref<const fiber::CancellationToken> cancellation() const noexcept {
			return _cancellation;
		}

		[[nodiscard]] ref<fiber::CancellationToken> cancellation() noexcept {
			return _cancellation;
		}
	};

	class Task :
		public TaskDelegate {
	public:
		using function_type = std::function<void()>;

		/**
		 * Destructor
		 */
		~Task() noexcept;

		/**
		 * Executes this wrapped operation
		 */
		void invoke() const;

	private:
		/**
		 * The wrapped function
		 */
		function_type _fnc;

		friend const non_owning_rptr<const Task> make_task(function_type&&, Lane);

		/**
		 * Constructor
		 *
		 * @param fnc_ The function.
		 * @param lane_ The lane.
		 */
		Task(_In_ function_type&& fnc_, const Lane lane_) noexcept;
	};

	/**
	 * Make Constructor for [Task]
	 *
	 * @param fnc_ The function.
	 * @param lane_ (Optional) The lane.
	 */
	const non_owning_rptr<const Task> make_task(
		_In_ Task::function_type&& fnc_,
		const Lane lane_ = Lane::eInherit
	);

	class RepetitiveTask :
		public TaskDelegate {
	public:
		using function_type = std::function<bool()>;

		/**
		 * Destructor
		 */
		~RepetitiveTask() noexcept;

		/**
		 * Executes this wrapper operation
		 *
		 * @returns True if it succeeds, false if it fails.
		 */
		[[nodiscard]] bool invoke() const;

	private:
		/**
		 * The wrapped function
		 */
		function_type _fnc;

		friend const non_owning_rptr<const RepetitiveTask> make_repetitive_task(function_type&&, Lane);

		/**
		 * Constructor
		 *
		 * @param fnc_ The function.
		 * @param lane_ The lane.
		 */
		RepetitiveTask(_In_ function_type&& fnc_, const Lane lane_) noexcept;
	};

	/**
	 * Make Constructor for [RepetitiveTask]
	 *
	 * @param fnc_ The function.
	 * @param lane_ (Optional) The lane.
	 */
	const non_owning_rptr<const RepetitiveTask> make_repetitive_task(
		_In_ RepetitiveTask::function_type&& fnc_,
		const Lane lane_ = Lane::eInherit
	);
}
