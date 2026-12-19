//
// pch.h
//

#pragma once

#include "gtest/gtest.h"

/* Jolt stays textual and precedes every import in a TU */
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/RegisterTypes.h>

/* Custom Includes */
// shortcut: borrows TestSchedulerEngine.hpp by relative path; promote it to a shared test-support bundle when a third bundle needs it
#include "../Engine.Scheduler.Test/TestSchedulerEngine.hpp"
