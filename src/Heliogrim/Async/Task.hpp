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
		TaskBase(cref<TaskType> type_) noexcept;

		TaskBase(mref<TaskBase> other_) noexcept;

		~TaskBase() noexcept;

	protected:
		TaskType _type;

	public:
		[[nodiscard]] TaskType type() const noexcept;

	protected:
		Lane _lane;

	public:
		[[nodiscard]] Lane lane() const noexcept;

		[[nodiscard]] ref<Lane> lane() noexcept;
	};

	struct Task final : public TaskBase {
	public:
		using this_type = Task;
		using underlying_type = TaskBase;

		using function_type = std::function<void()>;

	public:
		Task() noexcept;

		Task(_Inout_ mref<function_type> fnc_) noexcept;

		Task(cref<Task> other_) noexcept;

		Task(mref<Task> other_) noexcept;

		~Task() noexcept;

	private:
		function_type _fnc;

	public:
		[[nodiscard]] cref<function_type> fnc() const noexcept;

		[[nodiscard]] ref<function_type> fnc() noexcept;
	};

	struct RepetitiveTask final : public TaskBase {
	public:
		using this_type = RepetitiveTask;
		using underlying_type = TaskBase;

		using function_type = std::function<bool()>;

	public:
		RepetitiveTask() noexcept;

		RepetitiveTask(_Inout_ mref<function_type> fnc_) noexcept;

		RepetitiveTask(cref<RepetitiveTask> other_) noexcept;

		RepetitiveTask(mref<RepetitiveTask> other_) noexcept;

		~RepetitiveTask() noexcept;

	private:
		function_type _fnc;

	public:
		[[nodiscard]] cref<function_type> fnc() const noexcept;

		[[nodiscard]] ref<function_type> fnc() noexcept;
	};

	struct TickTask final : public TaskBase {
	public:
		using this_type = TickTask;
		using underlying_type = TaskBase;

		using function_type = std::function<void()>;

	public:
		TickTask() noexcept;

		TickTask(_Inout_ mref<function_type> fnc_) noexcept;

		TickTask(cref<TickTask> other_) noexcept;

		TickTask(mref<TickTask> other_) noexcept;

		~TickTask() noexcept;

	private:
		function_type _fnc;

	public:
		[[nodiscard]] cref<function_type> fnc() const noexcept;

		[[nodiscard]] ref<function_type> fnc() noexcept;
	};
}
