"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class BoneMeshChunk(Chunk):

    def format(self, pos):

        if self.version != 0x0744:
            raise VersionError

        reader = DataReader(self.data)

        header = self.read_header(reader)
        header.format(pos)
        num_vertices = header.find_field('nVerts').value
        for vertex_index in range(num_vertices):
            self.read_vertex(reader, vertex_index).format(pos)
        num_faces = header.find_field('nFaces').value
        for face_index in range(num_faces):
            self.read_face(reader, face_index).format(pos)

    def read_header(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FlagsDef('flags1', 'B', ['FLAG1_BONE_INFO']),
            chunk_utils.FlagsDef('flags2', 'B', ['FLAG2_HAS_VERTEX_COLOR', 'FLAG2_HAS_VERTEX_ALPHA']),
            chunk_utils.FieldDef('nVerts', 'i'),
            chunk_utils.FieldDef('nTVerts', 'i'),
            chunk_utils.FieldDef('nFaces', 'i'),
            chunk_utils.FieldDef('VertAnimID', 'i'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_vertex(self, reader, index):
        field_defs = ([
            chunk_utils.FieldDef('position[{0}]'.format(index), '3f'),
            chunk_utils.FieldDef('normal[{0}]'.format(index), '3f')
        ])
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def read_face(self, reader, index):
        field_defs = ([
            chunk_utils.FieldDef('vert_indices[{0}]'.format(index), '3i'),
            chunk_utils.FieldDef('mat_id[{0}]'.format(index), 'i')
        ])
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)
