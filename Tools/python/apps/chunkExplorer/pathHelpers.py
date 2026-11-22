"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import fnmatch
import os
import sys


def standardizeFilename(fname):
	f = os.path.normpath(fname)
	f = f.replace("\\", "/")
	while f.startswith("./"):
		f = f[2:]	
#	if f == ".":
#		f = ""
	return f



def _collectFilesRecursively(resList, sourceFolder, innerFolder, fileMask):
	if innerFolder.startswith("_"):
		return
	folder = os.path.join(sourceFolder, innerFolder)
	for file in os.listdir(folder):
		if file.startswith("_"):
			continue
		path = os.path.join(folder, file)
		innerPath = os.path.join(innerFolder, file)
		if os.path.isdir(path):
			_collectFilesRecursively(resList, sourceFolder, innerPath, fileMask)
		else:
			if fnmatch.fnmatch(file.lower(), fileMask):
				resList.append(standardizeFilename(innerPath))



def _addFileOrDirectory(lst, sourceFolder, item, fileMask):
	if len(item) <= 0:
		return
	if item.startswith("_"):
		return
	p = os.path.join(sourceFolder, item)
	if os.path.isdir(p):
		print "Adding directory {0}".format(item)
		_collectFilesRecursively(lst, sourceFolder, item, fileMask)
	elif fnmatch.fnmatch(os.path.basename(p).lower(), fileMask):
		print "Adding file '{0}' '{1}'".format(item, fileMask)
		lst.append(standardizeFilename(item))



def _readFileList(listFilename):
	resList = []
	f = open(listFilename, 'r')
	lines = f.readlines()
	f.close()
	for fname in lines:
		fname = fname.strip("\r\n")
		if len(fname) > 0:
			resList.append(standardizeFilename(fname))
	return resList



def collectFiles(sourceFolder, fileMask, fileSourcesList):
	lst = []
	for item in fileSourcesList:
		if len(item) <= 0:
			continue
		if item[0] == '@':
			if len(item) <= 1:
				print "*** List file name is missing after '@'"
			elif not os.path.exists(item[1:]):
				print "*** List file '{0}' does not exist".format(item[1:])
			else:
				print "Adding list file '{0}'".format(item[1:])
				filelist = _readFileList(item[1:])
				for e in filelist:
					_addFileOrDirectory(lst, sourceFolder, e, fileMask)
		else:
			_addFileOrDirectory(lst, sourceFolder, item, fileMask)
	return lst



def getFilesInFolder(folder, fileMask):
	lst = []
	for file in os.listdir(folder):
		path = os.path.join(folder, file)
		if not os.path.isdir(path):
			if fnmatch.fnmatch(file.lower(), fileMask):
				lst.append(file)
	return lst



def _addSubDirectories(resList, sourceFolder, innerFolder):
	folder = os.path.join(sourceFolder, innerFolder)
	for file in os.listdir(folder):
		if file.startswith("_"):
			continue
		path = os.path.join(folder, file)
		innerPath = os.path.join(innerFolder, file)
		if os.path.isdir(path):
			resList.append(standardizeFilename(innerPath))
			_addSubDirectories(resList, sourceFolder, innerPath)



def collectFolders(sourceFolder):
	if not os.path.isdir(sourceFolder):
		return []
	lst = [""]
	_addSubDirectories(lst, sourceFolder, "")
	return lst



def ensureFoldersExist(sourceFolder, fileList):
	s = set()
	for item in fileList:
		f = os.path.join(sourceFolder, item)
		d = os.path.dirname(f)
		s.add(d)
	for item in s:
		if not os.path.exists(item):
			os.makedirs(item)



if __name__ == "__main__":
	print 'This module is not standalone. Use it as "import pathHelpers" in other modules.'
	sys.exit(100)

