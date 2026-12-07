"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, DataReader


def read_string(reader):
    result = b""
    while True:
        try:
            c = reader.read(1)
        except Exception:
            break
        if c == b'\0':
            break
        result += c

    return result


class SourceInfoChunk(Chunk):
    # This is for the ChunkExplorer to visualize the SourceInfo Chunk

    def format(self, _pos):
        reader = DataReader(self.data)

        sourcefilename = read_string(reader)
        datetime = read_string(reader)
        if datetime.endswith("\n"):
            datetime = datetime[:-1]
            user, host = read_string(reader).split("@")
        else:
            datetime, user = datetime.split("\n")
            user, host = user.split("@")

        print("sourcefilename = '%s'" % sourcefilename)
        print("datetime = '%s'" % datetime)
        print("user = '%s'" % user)
        print("host = '%s'" % host)

    # Get source file name
    def get_source_filename(self):
        return self.get_info()[0]

    # Get the time and date
    def get_date_time(self):
        return self.get_info()[1]

    # Get the user
    def get_user(self):
        return self.get_info()[2]

    def get_host(self):
        return self.get_info()[3]

    # Get all the info
    def get_info(self):
        reader = DataReader(self.data)

        sourcefilename = read_string(reader)
        datetime = read_string(reader)
        if datetime.endswith(b"\n"):
            datetime = datetime[:-1]
            user, host = read_string(reader).split(b"@")
        else:
            datetime, user = datetime.split("\n")
            user, host = user.split("@")

        return sourcefilename, datetime, user, host

    def get_data(self):
        sourcefilename, datetime, user, host = self.get_info()
        return {'sourcefilename': sourcefilename,
                'datetime': datetime,
                'user': user,
                'host': host}
