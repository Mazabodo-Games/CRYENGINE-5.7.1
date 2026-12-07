"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils

vertex_field_defs = ([
    chunk_utils.FieldDef('obsolete0', '12s', chunk_utils.hex_dump),
    chunk_utils.FieldDef('pos', '3f'),
    chunk_utils.FieldDef('obsolete2', '12s', chunk_utils.hex_dump),
    chunk_utils.FieldDef('boneIDs', '4H'),
    chunk_utils.FieldDef('weights', '4f'),
    chunk_utils.FieldDef('blend', '4B')
])


class CompiledIntSkinVerticesChunk(Chunk):

    def format(self, pos):

        if self.version != 0x800:
            raise VersionError

        reader = DataReader(self.data)

        header_field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(header_field_defs)

        header_field_defs.extend((
            chunk_utils.FieldDef('reserved', '32s', chunk_utils.hex_dump),
        ))

        header = chunk_utils.read_fields('', self.bigendian, header_field_defs, reader)
        header.format(pos)

        num_vertices = (len(self.data) - chunk_utils.get_fields_size(header_field_defs)) / chunk_utils.get_fields_size(vertex_field_defs)

        print('VertexCount: {0}'.format(num_vertices))

        for vertex_index in range(num_vertices):
            self.read_vertex(reader, vertex_index).format(pos)

    def read_vertex(self, reader, vertex_index):

        return chunk_utils.read_fields('Vertex (%d)' % vertex_index, self.bigendian, vertex_field_defs, reader)
