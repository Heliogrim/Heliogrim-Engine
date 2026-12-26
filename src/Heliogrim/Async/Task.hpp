#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Scheduler;
#endif

namespace hg {
	using Lane = engine::scheduler::Lane;
	using TaskType = engine::scheduler::task::TaskType;

	class TaskBase {
	public:
		using this_type = TaskBase;

	protected:
		/**
		 * Constructor
		 *
		 * @param type_ The type mask entry for this task
		 */
		TaskBase(cref<TaskType> type_) noexcept;

		/**
		 * Move Constructor
		 *
		 * @param other_ The instance to move.
		 */
		TaskBase(mref<TaskBase> other_) noexcept;

		/**
		 * Destructor
		 */
		~TaskBase() noexcept;

	protected:
		/**
		 * The tasks type identifier
		 */
		TaskType _type;

	public:
		/**
		 * Get the tasks type
		 *
		 * @returns The TaskType of this task.
		 */
		[[nodiscard]] TaskType type() const noexcept;

	protected:
		/**
		 * The lane of this task
		 */
		Lane _lane;

	public:
		/**
		 * Get the tasks lane
		 *
		 * @returns The Lane of this task.
		 */
		[[nodiscard]] Lane lane() const noexcept;

		/**
		 * Get the tasks lane
		 *
		 * @returns A reference to the Lane of this task.
		 */
		[[nodiscard]] ref<Lane> lane() noexcept;
	};

	struct Task final : public TaskBase {
	public:
		using this_type = Task;
		using underlying_type = TaskBase;

		using function_type = std::function<void()>;

	public:
		/**
		 * Default Constructor
		 */
		Task() noexcept;

		/**
		 * Constructor
		 *
		 * @param fnc_ The function to handle as task
		 */
		Task(_Inout_ mref<function_type> fnc_) noexcept;

		/**
		 * Copy Constructor
		 *
		 * @param other_ The task to copy from
		 */
		Task(cref<Task> other_) noexcept;

		/**
		 * Move Constructor
		 *
		 * @param other_ The task to move from
		 */
		Task(mref<Task> other_) noexcept;

		/**
		 * Destructor
		 */
		~Task() noexcept;

	private:
		/**
		 * The function handled as task
		 */
		function_type _fnc;

	public:
		/**
		 * Get the handled function
		 *
		 * @returns A const reference to the handled function
		 */
		[[nodiscard]] cref<function_type> fnc() const noexcept;

		/**
		 * Get the handled function
		 *
		 * @returns A reference to the handled function
		 */
		[[nodiscard]] ref<function_type> fnc() noexcept;
	};

	struct RepetitiveTask final : public TaskBase {
	public:
		using this_type = RepetitiveTask;
		using underlying_type = TaskBase;

		using function_type = std::function<bool()>;

	public:
		/**
		 * Default Constructor
		 */
		RepetitiveTask() noexcept;

		/**
		 * Constructor
		 *
		 * @param fnc_ The function to handle as task
		 */
		RepetitiveTask(_Inout_ mref<function_type> fnc_) noexcept;

		/**
		 * Copy Constructor
		 *
		 * @param other_ The repetitive task to copy from
		 */
		RepetitiveTask(cref<RepetitiveTask> other_) noexcept;

		/**
		 * Move Constructor
		 *
		 * @param other_ The repetitive task to move from
		 */
		RepetitiveTask(mref<RepetitiveTask> other_) noexcept;

		/**
		 * Destructor
		 */
		~RepetitiveTask() noexcept;

	private:
		/**
		 * The function handled as task
		 */
		function_type _fnc;

	public:
		/**
		 * Get the handled function
		 *
		 * @returns A const reference to the handled function
		 */
		[[nodiscard]] cref<function_type> fnc() const noexcept;

		/**
		 * Get the handled function
		 *
		 * @returns A reference to the handled function
		 */
		[[nodiscard]] ref<function_type> fnc() noexcept;
	};

	struct TickTask final : public TaskBase {
	public:
		using this_type = TickTask;
		using underlying_type = TaskBase;

		using function_type = std::function<void()>;

	public:
		/**
		 * Default Constructor
		 */
		TickTask() noexcept;

		/**
		 * Constructor
		 *
		 * @param fnc_ The function to handle as task
		 */
		TickTask(_Inout_ mref<function_type> fnc_) noexcept;

		/**
		 * Copy Constructor
		 *
		 * @param other_ The tick task to copy from
		 */
		TickTask(cref<TickTask> other_) noexcept;

		/**
		 * Move Constructor
		 *
		 * @param other_ The tick task to move from
		 */
		TickTask(mref<TickTask> other_) noexcept;

		/**
		 * Destructor
		 */
		~TickTask() noexcept;

	private:
		/**
		 * The function handled as task
		 */
		function_type _fnc;

	public:
		/**
		 * Get the handled function
		 *
		 * @returns A const reference to the handled function
		 */
		[[nodiscard]] cref<function_type> fnc() const noexcept;

		/**
		 * Get the handled function
		 *
		 * @returns A reference to the handled function
		 */
		[[nodiscard]] ref<function_type> fnc() noexcept;
	};
}
