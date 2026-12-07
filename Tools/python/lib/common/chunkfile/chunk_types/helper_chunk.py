"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class HelperChunk(Chunk):

    def format(self, pos):

        if self.version == 0x744:

            reader = DataReader(self.data)

            header = self.read_header(reader)
            header.format(pos)

        else:
            raise VersionError

    def read_header(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.EnumDef(
                'type', 'i', ['HP_POINT', 'HP_DUMMY', 'HP_XREF', 'HP_CAMERA', 'HP_GEOMETRY']),
            chunk_utils.FieldDef('size', '3f'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)
