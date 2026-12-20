// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Tasks: Keep the editor responsive during batch work.
#pragma once

#include <QString>

#include <functional>

namespace TextureToolkit
{
namespace Tasks
{
bool IsMainThread();
//! Runs on the main thread and waits. Executes inline on the main thread.
void RunOnMainThread(const std::function<void()>& function);
//! Runs on a worker thread while the editor keeps processing events. False when the function threw.
bool RunInBackground(const std::function<void()>& function);

//! Only one toolkit job may run at a time.
bool TryBeginJob();
void EndJob();
bool IsBusy();

void RequestCancel();
bool IsCancelRequested();

void    SetProgress(int done, int total, const QString& message);
int     GetProgressDone();
int     GetProgressTotal();
QString GetProgressMessage();
}
}
// End of Code Modification - Texture Toolkit Tasks
