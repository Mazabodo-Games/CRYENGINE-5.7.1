"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class MeshChunk(Chunk):

    def get_name_extras(self):
        if self.version == 0x800 or self.version == 0x801:
            return 'compiled'
        if self.version == 0x744 or self.version == 0x745:
            return 'uncompiled'
        return 'unknown'

    def format(self, pos):

        if self.version == 0x800 or self.version == 0x801:

            reader = DataReader(self.data)

            header = self.read_header_801(reader)
            header.format(pos)

        elif self.version == 0x744 or self.version == 0x745:

            reader = DataReader(self.data)

            header = self.read_header_745(reader)
            header.format(pos)

            has_topology_ids = header.find_field('flags2').flag_set('FLAG2_HAS_TOPOLOGY_IDS')

            num_vertices = header.find_field('nVerts').value
            for vertex_index in range(num_vertices):
                self.read_vertex(reader, vertex_index).format(pos)
            num_faces = header.find_field('nFaces').value
            for face_index in range(num_faces):
                self.read_face(reader, not has_topology_ids, face_index).format(pos)

            if has_topology_ids:
                for vertex_index in range(num_vertices):
                    self.read_topology_id(reader, vertex_index).format(pos)

            num_texverts = header.find_field('nTVerts').value
            if num_texverts:
                for uv_index in range(num_texverts):
                    self.read_uv(reader, uv_index).format(pos)
                if not has_topology_ids:
                    for tex_face_index in range(num_faces):
                        self.read_tex_face(reader, tex_face_index).format(pos)
            if header.find_field('flags1').flag_set('FLAG1_BONE_INFO'):
                print('Bone links count: {0} (same as vertex count)'.format(num_vertices))
                for vertex_index in range(num_vertices):
                    num_links_object = self.read_num_bone_links(reader, vertex_index)
                    num_links_object.format(pos)
                    num_links = num_links_object.find_field('num_links[{0}]'.format(vertex_index)).value
                    for _link_index in range(num_links):
                        self.read_bone_link(reader).format(pos)
            if header.find_field('flags2').flag_set('FLAG2_HAS_VERTEX_COLOR'):
                print('Color count: {0} (same as vertex count)'.format(num_vertices))
                for vertex_index in range(num_vertices):
                    self.read_vertex_color(reader, vertex_index).format(pos)
            if header.find_field('flags2').flag_set('FLAG2_HAS_VERTEX_ALPHA'):
                print('Alpha count: {0} (same as vertex count)'.format(num_vertices))
                for vertex_index in range(num_vertices):
                    self.read_alpha(reader, vertex_index).format(pos)

        else:
            raise VersionError

    def read_header_801(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FlagsDef('flags1', 'I', ['MESH_IS_EMPTY', 'HAS_TEX_MAPPING_DENSITY', 'HAS_EXTRA_WEIGHTS', 'HAS_FACE_AREA']),
            chunk_utils.FieldDef('flags2', 'I', hex),

            chunk_utils.FieldDef('nVerts', 'i'),
            chunk_utils.FieldDef('nIndices', 'i'),
            chunk_utils.FieldDef('nSubSets', 'i'),

            chunk_utils.FieldDef('nSubsetsChunkId', 'i'),
            chunk_utils.FieldDef('nVertAnimID', 'i'),

            chunk_utils.FieldDef('nStreamChunkID', '16i'),

            chunk_utils.FieldDef('nPhysicsDataChunk', '4i'),

            chunk_utils.FieldDef('bboxMin', '3f'),
            chunk_utils.FieldDef('bboxMax', '3f'),

            chunk_utils.FieldDef('texMappingDensity', 'f'),

            chunk_utils.FieldDef('geometricMeanFaceArea', 'f'),

            chunk_utils.FieldDef('reserved', '120B', chunk_utils.hex_dump),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_header_745(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FlagsDef('flags1', 'B', ['FLAG1_BONE_INFO']),
            chunk_utils.FlagsDef('flags2', 'B', ['FLAG2_HAS_VERTEX_COLOR', 'FLAG2_HAS_VERTEX_ALPHA', 'FLAG2_HAS_TOPOLOGY_IDS', ]),
            chunk_utils.FieldDef('_padding_', '2B', chunk_utils.hex_dump),
            chunk_utils.FieldDef('nVerts', 'i'),
            chunk_utils.FieldDef('nTVerts', 'i'),
            chunk_utils.FieldDef('nFaces', 'i'),
            chunk_utils.FieldDef('VertAnimID', 'i'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_vertex(self, reader, vertex_index):
        field_defs = ([
            chunk_utils.FieldDef('position[{0}]'.format(vertex_index), '3f'),
            chunk_utils.FieldDef('normal[{0}]'.format(vertex_index), '3f')
        ])

        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def read_face(self, reader, has_smoothing_group, face_index):
        field_defs = [
            chunk_utils.FieldDef('vert_indices[{0}]'.format(face_index), '3i'),
            chunk_utils.FieldDef('mat_id[{0}]'.format(face_index), 'i'),
        ]
        if has_smoothing_group:
            field_defs.append(chunk_utils.FieldDef('smoothing_group[{0}]'.format(face_index), 'i'))

        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def read_topology_id(self, reader, vertex_index):
        field_defs = ([
            chunk_utils.FieldDef('topology_id[{0}]'.format(vertex_index), 'i'),
        ])
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def read_uv(self, reader, tex_face_index):

        field_defs = ([
            chunk_utils.FieldDef('uv[{0}]'.format(tex_face_index), '2f')
        ])
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def read_tex_face(self, reader, tex_face_index):

        field_defs = ([
            chunk_utils.FieldDef('tex_face_vert_indices[{0}]'.format(tex_face_index), '3i')
        ])
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def read_num_bone_links(self, reader, bone_index):
        field_defs = ([
            chunk_utils.FieldDef('num_links[{0}]'.format(bone_index), 'I')
        ])
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def read_bone_link(self, reader):
        field_defs = ([
            chunk_utils.FieldDef('bone_id', 'i'),
            chunk_utils.FieldDef('offset', '3f'),
            chunk_utils.FieldDef('blending', 'f')
        ])
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def read_vertex_color(self, reader, vertex_index):
        field_defs = ([
            chunk_utils.FieldDef('rgb[{0}]'.format(vertex_index), '3B')
        ])
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def read_alpha(self, reader, vertex_index):
        field_defs = ([
            chunk_utils.FieldDef('alpha[{0}]'.format(vertex_index), 'B')
        ])
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def get_streams_chunk_ids(self):
        reader = DataReader(self.data)
        header = self.read_header_801(reader)
        ids = header.find_field('nStreamChunkID').value
        return ids

    def get_vertex_count(self):
        reader = DataReader(self.data)
        if self.version == 0x800 or self.version == 0x801:
            header = self.read_header_801(reader)
        elif self.version == 0x744 or self.version == 0x745:
            header = self.read_header_745(reader)
        return header.find_field('nVerts').value
