@echo off
set path=%~dp0
cd %path%
start ..\..\python27\pythonw.exe chunkexplorer.py "%1%"
