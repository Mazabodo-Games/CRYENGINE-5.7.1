"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class BoneInitialPosChunk(Chunk):

    def format(self, pos):

        if self.version != 0x1:
            raise VersionError

        reader = DataReader(self.data)

        header = self.read_header(reader)
        header.format(pos)
        num_bones = header.find_field('numBones').value
        for bone_index in range(num_bones):
            self.read_bone(reader, bone_index).format(pos)

    def read_header(self, reader):

        field_defs = ([
            chunk_utils.FieldDef('nChunkIdMesh', 'I'),
            chunk_utils.FieldDef('numBones', 'I')
        ])

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_bone(self, reader, bone_index):

        field_defs = ([
            chunk_utils.FieldDef('transform row 1', '3f'),
            chunk_utils.FieldDef('transform row 2', '3f'),
            chunk_utils.FieldDef('transform row 3', '3f'),
            chunk_utils.FieldDef('transform row 4', '3f')
        ])

        return chunk_utils.read_fields('Bone Initial Transform (%d)' % bone_index, self.bigendian, field_defs, reader)
