"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import sys
import chunkfile


def dump_file(srcFile, tgtFile):
    tgt = open(tgtFile, 'w')
    # outfile = os.fdopen(outfile, 'w')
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
    if len(argv) != 3:
        print "Usage: python dump_chunk_file.py sourceFile targetDumpFile"
        return 1

    dump_file(argv[1], argv[2])

    return 0


if __name__ == "__main__":
    print len(sys.argv)
    res = main(sys.argv)
    sys.exit(res)
