"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import chunkfile
import sys

try:
	script, filename, position = sys.argv
	position = int(position)
except:
	print 'Usage: <script> <filename> <position>'
	sys.exit(0)


chunk_file = chunkfile.load_chunk_file(filename)

print ''
print 'Finding ranges at offset = 0x%.8X:' % position
print ''

ranges = [r for r in chunk_file.offset_map if position >= r.bounds[0] and position < r.bounds[1]]

if ranges:
	for range in ranges:
		range.format()
else:
	print '<NO RANGES FOUND>' % position


