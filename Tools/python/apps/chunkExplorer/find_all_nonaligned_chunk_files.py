"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import chunkfile
import fnmatch


def main():
    # fill in build root path!:
    ROOT = ''

    print "Nonaligned chunk files in " + ROOT

    print ".chr:"
    filenames = scan_folder(ROOT, "*.chr")
    for filename in filenames:
        full_filename = ROOT + "\\" + filename
        if is_nonaligned_chunk_file(full_filename):
            print "{0}".format(full_filename)

    print ".cgf:"
    filenames = scan_folder(ROOT, "*.cgf")
    for filename in filenames:
        full_filename = ROOT + "\\" + filename
        if is_nonaligned_chunk_file(full_filename):
            print "{0}".format(full_filename)

    print ".cga:"
    filenames = scan_folder(ROOT, "*.cga")
    for filename in filenames:
        full_filename = ROOT + "\\" + filename
        if is_nonaligned_chunk_file(full_filename):
            print "{0}".format(full_filename)

    print "Done"


def scan_folder(root, mask, subpath=""):
    result = []
    files = os.listdir(root + "\\" + subpath)
    for f in files:
        if len(f) == 0:
            continue
        if f == "." or f == "..":
            continue
        file_subpath = f
        if len(subpath) != 0:
            file_subpath = subpath + "\\" + f
        if os.path.isdir(root + "\\" + file_subpath):
            result += scan_folder(root, mask, file_subpath)
        elif fnmatch.fnmatch(f, mask):
            result += [file_subpath]
    return result


def is_nonaligned_chunk_file(filename):
    try:
        chunk_file = chunkfile.load_chunk_file(filename)
    except chunkfile.BadChunkFileFormatError:
        print "This is not a chunk file: {0}".format(filename)
        return True

    return chunk_file.version != 0x745


if __name__ == '__main__':
    main()
