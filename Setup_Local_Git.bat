@echo off
REM Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
REM Anyone interested is welcome to use and improve it.

setlocal

rem Local Git setup helper for this CryEngine checkout.
rem It creates a source-focused local repository using the project .gitignore,
rem removes ignored files from the index without deleting them from disk, and
rem creates the first baseline commit only when the repository has no commits.

cd /d "%~dp0"

echo.
echo ============================================================
echo  CryEngine Local Git Setup
echo ============================================================
echo.

where git >nul 2>nul
if errorlevel 1 (
    echo ERROR: Git was not found in PATH.
    echo Install Git for Windows or open this script from a shell that can run git.
    exit /b 1
)

if not exist ".git\HEAD" (
    echo Initializing local Git repository...
    git init
    if errorlevel 1 exit /b 1
) else (
    echo Existing Git repository found.
)

echo Configuring local line-ending behavior...
git config --local core.autocrlf false
if errorlevel 1 exit /b 1

echo Adding files allowed by .gitignore...
git add .
if errorlevel 1 exit /b 1

git rev-parse --verify HEAD >nul 2>nul
if errorlevel 1 (
    echo Creating initial local baseline commit...
    git diff --cached --quiet
    if errorlevel 1 (
        git commit -m "Initial local CryEngine source baseline"
        if errorlevel 1 exit /b 1
    ) else (
        echo Nothing to commit.
    )
) else (
    echo Repository already has commits. No automatic commit was created.
    echo Review pending changes with: git status --short
)

echo Compacting local Git database...
git gc --prune=now
if errorlevel 1 exit /b 1

echo.
echo Final status:
git status --short

echo.
echo Last commit:
git log --oneline -1

echo.
echo Git object summary:
git count-objects -vH

echo.
echo Done.
exit /b 0
