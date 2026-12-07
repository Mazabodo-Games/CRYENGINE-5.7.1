"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import chunkfile.chunks
import fnmatch
import zipfile_cry as zipfile


REPORTFILE = "report_filesWithoutNormals.txt"
TMPFILE = "temp.dat"


def main(argv):
    # fill in build root path!:
    ROOT = ''

    if len(argv) < 1:
        print "Usage: python find_all_meshes_without_normals.py [{pak file}]"
        return 1

    removeFile(REPORTFILE)

    print "Meshes without normals"

    if len(argv) >= 2:
        for filename in argv[1:]:
            zipFiles = []
            if fnmatch.fnmatch(filename, "*.zip") or fnmatch.fnmatch(filename, "*.pak"):
                zipFiles.append(filename)
            else:
                for p in ("*.zip", "*.pak"):
                    print "Scanning folder {0} for {1}".format(filename, p)
                    files = scanFolder(filename, p)
                    zipFiles.extend([filename + "\\" + f for f in files])
            for zipFile in zipFiles:
                processFilesInZip(zipFile, ("*.cgf", "*.chr", "*.cga"))
    else:
        processFilesInFolder(ROOT)

    print "Done"


def removeFile(filename):
    try:
        os.remove(filename)
    except OSError:
        pass


def report(filename, message):
    with open(filename, 'at') as f:
        print >> f, message


def scanFolder(root, mask, subpath=""):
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
            result += scanFolder(root, mask, file_subpath)
        elif fnmatch.fnmatch(f, mask):
            result += [file_subpath]
    return result


def hasNormals(filename):
    try:
        chunk_file = chunkfile.load_chunk_file(filename)
    except chunkfile.BadChunkFileFormatError:
        print "This is not a chunk file: {0}".format(filename)
        return False

    meshFound = False
    for id_, typ, _pos, _name in chunk_file.iter_chunk_entries():
        if chunkfile.chunks.get_chunk_name_by_typecode(typ) == 'Mesh':
            meshFound = True
            _pos, chunk = chunk_file.get_chunk(id_)
            ids = chunk.get_streams_chunk_ids()
            if ids[1] > 0:
                return True
    if not meshFound:
        print "There is no mesh data in file: {0}".format(filename)

    """ An alternative method  - just searches for a single chunk with normals
    for id, type, pos, name in chunk_file.iter_chunk_entries():
        if chunkfile.chunks.get_chunk_name_by_typecode(type) == 'DataStream':
        if type == datastreamType:
            pos, chunk = chunk_file.get_chunk(id)

            nStreamType = chunk.get_stream_type()
            if nStreamType == 1:
                return True
    """

    return False


def processFilesInZip(zipFilename, patterns):
    print "Reading zip {0}".format(zipFilename)
    try:
        z = zipfile.ZipFile(zipFilename, "r")
    except:
        print "Failed to open zip file"
        return
    zList = z.namelist()
    for i, filename in enumerate(zList):
        print "\r%d of %d" % (i, len(zList)),
        processIt = False
        for p in patterns:
            if fnmatch.fnmatch(filename.lower(), p):
                processIt = True
                break
        if not processIt:
            continue

#       print filename
        bytes_ = z.read(filename)
#       print len(bytes)

        removeFile(TMPFILE)
        with open(TMPFILE, 'wb') as f:
            f.write(bytes_)

        if not hasNormals(TMPFILE):
            s = "{0}".format(filename)
            print ""
            print s
            report(REPORTFILE, s)
            print "\r                       \r",

    removeFile(TMPFILE)


def processFilesInFolder(folderName):
    print ".chr:"
    filenames = scanFolder(folderName, "*.chr")
    for i, filename in enumerate(filenames):
        print "\r%d of %d" % (i, len(filenames)),
        full_filename = folderName + "\\" + filename
        if not hasNormals(full_filename):
            s = "{0}".format(full_filename)
            print ""
            print s
            report(REPORTFILE, s)
    print "\r                       \r",

    print ".cgf:"
    filenames = scanFolder(folderName, "*.cgf")
    for i, filename in enumerate(filenames):
        print "\r%d of %d" % (i, len(filenames)),
        full_filename = folderName + "\\" + filename
        if not hasNormals(full_filename):
            s = "{0}".format(full_filename)
            print ""
            print s
            report(REPORTFILE, s)
    print "\r                       \r",

    print ".cga:"
    filenames = scanFolder(folderName, "*.cga")
    for i, filename in enumerate(filenames):
        print "\r%d of %d" % (i, len(filenames)),
        full_filename = folderName + "\\" + filename
        if not hasNormals(full_filename):
            s = "{0}".format(full_filename)
            print ""
            print s
            report(REPORTFILE, s)
    print "\r                       \r",


if __name__ == "__main__":
    sys.exit(main(sys.argv))
