// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator Background Tasks: Keep the editor responsive while LODs are generated and baked.
// Heavy CPU work runs on a worker thread while the editor's own event loop keeps running, so the viewport,
// progress bar and Cancel button stay alive. Engine objects, materials and files that are not thread-safe
// are touched only through RunOnMainThread, which executes inline when the caller already is the main thread.
#pragma once

#include <functional>

namespace LODGeneratorTasks
{
//! True on the thread that owns the editor UI and the engine objects.
bool IsMainThread();

//! Runs the function on the main thread and waits for it. Executes inline on the main thread.
void RunOnMainThread(const std::function<void()>& function);

//! Runs the function on a worker thread while the main thread keeps processing editor events.
//! Called from a worker thread it simply runs inline. Exceptions are caught and reported as false.
bool RunInBackground(const std::function<void()>& function);

//! Splits [0, count) across the available cores; each index is processed exactly once.
//! Stops handing out new indices once cancellation is requested. Callers keep output deterministic
//! by writing only to storage owned by the processed index.
void ParallelFor(int count, const std::function<void(int)>& function);

//! Cooperative cancellation shared by the active LOD Generator job.
void ResetCancel();
void RequestCancel();
bool IsCancelRequested();

//! Fraction [0, 1] of the inner loop the backend is currently running; negative when unknown.
void  SetStepProgress(float fraction);
float GetStepProgress();
} // namespace LODGeneratorTasks
// End of Code Modification - LOD Generator Background Tasks
