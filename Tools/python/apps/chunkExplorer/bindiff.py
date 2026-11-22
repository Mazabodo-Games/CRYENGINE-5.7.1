"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import tempfile
import asciidump
import subprocess


try:
    script, filename1, filename2 = sys.argv
except:
    print 'useage <script> <filename1> <filename2>'
    sys.exit(0)


filenames = filename1, filename2


outfilenames = []
for fileindex, infile in enumerate(filenames):
    outfile, outfilename = tempfile.mkstemp('FILE%d' % (fileindex + 1))
    outfilenames.append(outfilename)
    for index, line in enumerate(asciidump.asciidump(file(filenames[fileindex], 'rb'))):
        os.write(outfile, ('0x%.8X  ' % (index * asciidump.chars_per_line)) + line + '\n')
    os.close(outfile)
