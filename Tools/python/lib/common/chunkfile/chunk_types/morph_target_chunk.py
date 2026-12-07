"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class MorphTargetChunk(Chunk):

    def format(self, pos):

        if self.version == 0x1:

            reader = DataReader(self.data)

            header = self.read_header_v1(reader)
            header.format(pos)

            num_target_vertices = header.find_field('numMorphVertices').value
            for target_vertex_index in range(num_target_vertices):
                self.read_mesh_morph_target_vertex(reader, target_vertex_index).format(pos)

            string_length = self.size - reader.position
            self.read_name(reader, string_length).format(pos)

        else:
            raise VersionError

    def read_header_v1(self, reader):

        field_defs = ([
            chunk_utils.FieldDef('nChunkIdMesh', 'I', hex),
            chunk_utils.FieldDef('numMorphVertices', 'I')
        ])
        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_mesh_morph_target_vertex(self, reader, target_vertex_index):
        field_defs = ([
            chunk_utils.FieldDef('morphTargetVertex[{0}].nVertexId'.format(target_vertex_index), 'I'),
            chunk_utils.FieldDef('morphTargetVertex[{0}].ptVertex'.format(target_vertex_index), '3f')
        ])
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def read_name(self, reader, string_length):
        field_defs = ([
            chunk_utils.FieldDef('name', '%ds' % string_length, chunk_utils.strz_add_quotes)
        ])
        return chunk_utils.read_fields('name', self.bigendian, field_defs, reader)
