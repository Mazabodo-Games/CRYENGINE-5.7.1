"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import asciidump
import sys

try:
	script, filename = sys.argv
except:
	print 'useage <script> <filename>'
	sys.exit(0)


for index, line in enumerate(asciidump.asciidump(file(filename, 'rb'))):
	print ('0x%.8x' % (index * asciidump.chars_per_line)), line


