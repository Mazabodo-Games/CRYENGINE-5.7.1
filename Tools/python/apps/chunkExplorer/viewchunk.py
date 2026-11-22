"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import chunkfile
import sys

if __name__ == "__main__":
	try:
		script, filename, chunk_id = sys.argv
		chunk_id = int(chunk_id, 0)
	except:
		print 'Usage: <script> <filename> <chunk_id>'
		sys.exit(0)

	chunkfile.view_chunk_by_id(filename, chunk_id)


