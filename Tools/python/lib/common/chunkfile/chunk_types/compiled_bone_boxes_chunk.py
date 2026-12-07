"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class CompiledBoneBoxesChunk(Chunk):

    def format(self, pos):

        if self.version != 0x800 and self.version != 0x801:
            raise VersionError

        reader = DataReader(self.data)

        header = self.read_header(reader)
        header.format(pos)

        num_indices = header.find_field('indexCount').value
        for i in range(num_indices):
            r = chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef('index[{0}]'.format(i), 'h')], reader)
            r.format(pos)

    def read_header(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('boneId', 'i'),
            chunk_utils.FieldDef('AABBmin', '3f'),
            chunk_utils.FieldDef('AABBmax', '3f'),
            chunk_utils.FieldDef('indexCount', 'i'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)
