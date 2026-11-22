"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class CompiledMorphTargetsChunk(Chunk):

    def format(self, pos):

        if self.version == 0x0800 or self.version == 0x0801:

            reader = DataReader(self.data)

            header = self.read_header(reader)
            header.format(pos)

            num_morph_targets = header.find_field('numMorphTargets').value
            for morph_target_index in range(num_morph_targets):
                morph_target_header = self.read_morph_target_header_v1(reader, morph_target_index)
                morph_target_header.format(pos)

                name_length = morph_target_header.find_field('NameLength').value
                self.read_morph_target_name(reader, name_length).format(pos)

                int_vertex_count = morph_target_header.find_field('numIntVertices').value
                for target_vertex_index in range(int_vertex_count):
                    self.read_morph_target_int_vertex(reader, target_vertex_index).format(pos)

                ext_vertex_count = morph_target_header.find_field('numExtVertices').value
                for target_vertex_index in range(ext_vertex_count):
                    self.read_morph_target_ext_vertex(reader, target_vertex_index).format(pos)

        else:
            raise VersionError

    def read_header(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('numMorphTargets', 'I'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_morph_target_header_v1(self, reader, morph_target_index):

        field_defs = ([
            chunk_utils.FieldDef('MeshID', 'I', hex),
            chunk_utils.FieldDef('NameLength', 'I'),
            chunk_utils.FieldDef('numIntVertices', 'I'),
            chunk_utils.FieldDef('numExtVertices', 'I')
        ])

        return chunk_utils.read_fields('MorphTarget[{0}]'.format(morph_target_index), self.bigendian, field_defs, reader)

    def read_morph_target_name(self, reader, string_length):
        field_defs = ([
            chunk_utils.FieldDef('name', '%ds' % string_length, chunk_utils.strz_add_quotes)
        ])

        return chunk_utils.read_fields('name', self.bigendian, field_defs, reader)

    def read_morph_target_int_vertex(self, reader, target_vertex_index):
        field_defs = ([
            chunk_utils.FieldDef('IntVertex[{0}].nVertexId'.format(target_vertex_index), 'I'),
            chunk_utils.FieldDef('IntVertex[{0}].ptVertex'.format(target_vertex_index), '3f')
        ])
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def read_morph_target_ext_vertex(self, reader, target_vertex_index):
        field_defs = ([
            chunk_utils.FieldDef('ExtVertex[{0}].nVertexId'.format(target_vertex_index), 'I'),
            chunk_utils.FieldDef('ExtVertex[{0}].ptVertex'.format(target_vertex_index), '3f')
        ])
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)
