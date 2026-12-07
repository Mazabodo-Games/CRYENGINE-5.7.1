"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import glob
import os
import subprocess
import sys

import chunkfile
import pathHelpers


def dump_file(srcFile, tgtFile):
	tgt = open(tgtFile, 'w')
#	outfile = os.fdopen(outfile, 'w')
	oldstdout = sys.stdout
	sys.stdout = tgt

	chunk_file = chunkfile.load_chunk_file(srcFile)

	for chunk, pos in chunk_file.iter_chunks():
		print '-' * 70
		chunkfile.view_chunk(chunk, pos)
		print ''

	sys.stdout = oldstdout
	tgt.close()



def main(argv):
	if len(argv) < 4:
		print "Usage: python dump_chunk_files.py targetRootDir sourceRootDir {filemask}"
		return 1
				
	targetRootDir = pathHelpers.standardizeFilename(os.path.abspath(argv[1]))
	sourceRootDir = pathHelpers.standardizeFilename(os.path.abspath(argv[2]))
	print "targetRootDir: " + targetRootDir
	print "sourceRootDir: " + sourceRootDir
	
	totalFiles = 0
			
	for fileMask in argv[3:]:
		fileDir = os.path.dirname(fileMask)
		fileName = os.path.basename(fileMask)
	
		if not fileDir:
			fileDir = "."

		print ""
		print "=" * 60
		print ""
		print "fileMask: " + fileMask
		print "fileDir: " + fileDir
		print "fileName: " + fileName
		
#		fileList = glob.glob(fileMask)

		fileList = pathHelpers.collectFiles(sourceRootDir, fileName, (fileDir,))

		print ""
		print "# files found:" + str(len(fileList))
		print "=" * 60

		totalFiles += len(fileList)

		print "Creating target folders..."
		pathHelpers.ensureFoldersExist(targetRootDir, fileList)
		
		for fname in fileList:
#			name = fname[len(prefix) : -len(suffix)]

			srcFile = pathHelpers.standardizeFilename(os.path.join(sourceRootDir, fname))
			tgtFile = pathHelpers.standardizeFilename(os.path.join(targetRootDir, fname + ".dump"))

			print "-" * 40
			print "src: " + srcFile
			print "tgt: " + tgtFile
			
			dump_file(srcFile, tgtFile)

#			subprocess.check_call(["..\\3rdparty\\premake\\premake4.exe", "--file=" + fname, toolset])

	print ""
	print "=" * 60
	print "Done: {0} file(s)".format(totalFiles)
	print "=" * 60

	return 0



if __name__ == "__main__":
	print len(sys.argv)
	res = main(sys.argv)
	sys.exit(res)

