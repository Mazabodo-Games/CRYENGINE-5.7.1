"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class BreakablePhysicsChunk(Chunk):

    def format(self, pos):
        if self.version == 0x1:
            reader = DataReader(self.data)

            header = self.read_header(reader)
            header.format(pos)

            num_vtx = header.find_field('nRetVtx').value
            num_tets = header.find_field('nRetTets').value

            for i in range(num_vtx):
                chunk_utils.read_fields(None, self.bigendian, (chunk_utils.FieldDef('vtx[{0}]'.format(i), '3f'),), reader).format(pos)

            for i in range(num_tets):
                chunk_utils.read_fields(None, self.bigendian, (chunk_utils.FieldDef('tets[{0}]'.format(i), '4i'),), reader).format(pos)

        else:
            raise VersionError

    def read_header(self, reader):
        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend([
            chunk_utils.FieldDef('granularity', 'I', hex),
            chunk_utils.FieldDef('nMode', 'i'),
            chunk_utils.FieldDef('nRetVtx', 'i'),
            chunk_utils.FieldDef('nRetTets', 'i'),
            chunk_utils.FieldDef('nReserved', '10i'),
        ])
        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)
