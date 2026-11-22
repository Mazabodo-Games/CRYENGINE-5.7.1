"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile import load_chunk_file
import sys

try:
	script, filename = sys.argv
except:
	print 'Usage: <script> <filename>'
	sys.exit(0)


chunk_file = load_chunk_file(filename)
for id, type, pos, name in chunk_file.iter_chunk_entries():
	if len(name):
		name = '<' + name + '>'
	print 'id = %.4d    type = 0x%.8X    pos = 0x%.8X' % (id, type, pos)


