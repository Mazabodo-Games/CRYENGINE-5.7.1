"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import chunkfile.chunks
import fnmatch
import zipfile_cry as zipfile


reportFile = "report_filesWithMultipleMeshesAndLods.txt"
tmpFile = "temp.dat"
reportSet = set()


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


def isFileMatching(filename):
    try:
        chunk_file = chunkfile.load_chunk_file(filename)
    except chunkfile.BadChunkFileFormatError:
        print "This is not a chunk file: {0}".format(filename)
        return False

    meshCount = 0
    for id_, typ, _pos, _name in chunk_file.iter_chunk_entries():
        if chunkfile.chunks.get_chunk_name_by_typecode(typ) == 'Mesh':
            _pos, chunk = chunk_file.get_chunk(id_)
            ids = chunk.get_streams_chunk_ids()
            if ids[0] > 0:  # positions stream is not empty
                meshCount += 1
                if meshCount > 1:
                    return True

    if meshCount <= 0:
        print "There is no mesh data in file: {0}".format(filename)

    return False


def processFilesInZip(zipFilename):
    print "Reading zip {0}".format(zipFilename)
    try:
        z = zipfile.ZipFile(zipFilename, "r")
    except:
        print "Failed to open zip file"
        return

    zSet = set([f.lower() for f in z.namelist()])
    zDir = dict([(f.lower(), f) for f in z.namelist()])

    for i, f1 in enumerate(zSet):
        print "\r%d of %d" % (i, len(zSet)),
        if fnmatch.fnmatch(f1, "*_lod1.cgf"):
            f0 = f1[:-9] + ".cgf"
            if f0 in zSet:
                fzip = zDir[f0]
                bytes_ = z.read(fzip)

                removeFile(tmpFile)
                with open(tmpFile, 'wb') as fi:
                    fi.write(bytes_)

                if isFileMatching(tmpFile):
                    reportSet.add(fzip.lower())
    print "\r                       \r",

    removeFile(tmpFile)


def main(argv):
    if len(argv) < 2:
        print "Usage: python <filename.py> {pak file | folder with zip files}"
        return 1

    removeFile(reportFile)

    files = []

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
            processFilesInZip(zipFile)

    for e in sorted(reportSet):
        report(reportFile, e)

    print "Done"


if __name__ == "__main__":
    sys.exit(main(sys.argv))
