"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import asciidump
import sys
import tempfile
import os
import subprocess
import chunkfile

try:
	script, filename1, filename2 = sys.argv
	filenames = filename1, filename2
except:
	print 'usage <script> <filename1> <filename2>'
	sys.exit(0)


outfilenames = []
for fileindex, infile in enumerate(filenames):
	outfile, outfilename = tempfile.mkstemp('FILE%d' % (fileindex + 1))
	outfilenames.append(outfilename)
	outfile = os.fdopen(outfile, 'w')
	oldstdout = sys.stdout
	sys.stdout = outfile

	chunk_file = chunkfile.load_chunk_file(infile)

	for chunk, pos in chunk_file.iter_chunks():
		print '-' * 70
		chunkfile.view_chunk(chunk, pos)
		print ''

	sys.stdout = oldstdout
	outfile.close()

#subprocess.Popen(["C:\\Progra~1\\Perforce\\p4diff.exe", outfilenames[0], outfilenames[1]])
#subprocess.check_call(["C:\\Program Files\\Araxis\\Araxis Merge\\Compare.exe", "/max", "/2", outfilenames[0], outfilenames[1]])

subprocess.call(["C:\\Program Files\\Araxis\\Araxis Merge\\AraxisP4Diff.exe", outfilenames[0], outfilenames[1]])

os.unlink(outfilenames[0])
os.unlink(outfilenames[1])
