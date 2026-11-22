"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils, knownbonenames


class BoneAnimChunk(Chunk):

    def format(self, pos):

        if self.version != 0x290:
            raise VersionError

        reader = DataReader(self.data)

        header = self.read_header(reader)
        header.format(pos)
        num_bones = header.find_field('nBones').value
        for bone_index in range(num_bones):
            self.read_bone(reader, bone_index).format(pos)

    def read_header(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('nBones', 'i'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_bone(self, reader, bone_index):

        field_defs = ([
            chunk_utils.FieldDef('BoneID', 'i'),
            chunk_utils.FieldDef('ParentID', 'i'),
            chunk_utils.FieldDef('nChildren', 'i'),
            chunk_utils.FieldDef('ControllerID', 'I', knownbonenames.getBoneInfoByCrc32),
            chunk_utils.FieldDef('prop', '32s', chunk_utils.null_termin),
            chunk_utils.FieldDef('phys.nPhysGeom', 'i'),
            chunk_utils.FlagsDef('phys.flags', 'I', ['angle0_locked', 'angle1_locked', 'angle2_locked', 'angle0_limit_reached', 'angle1_limit_reached', 'angle2_limit_reached', 'angle0_auto_kd', 'angle1_auto_kd', 'angle2_auto_kd', 'joint_no_gravity', 'joint_isolated_accelerations', 'joint_expand_hinge', 'angle0_gimbal_locked', 'angle1_gimbal_locked', 'angle2_gimbal_locked', 'joint_dashpot_reached', 'joint_ignore_impulses']),
            chunk_utils.FieldDef('phys.min', '3f'),
            chunk_utils.FieldDef('phys.max', '3f'),
            chunk_utils.FieldDef('phys.spring_angle', '3f'),
            chunk_utils.FieldDef('phys.spring_tension', '3f'),
            chunk_utils.FieldDef('phys.damping', '3f'),
            chunk_utils.FieldDef('phys.framemtx[0]', '3f'),
            chunk_utils.FieldDef('phys.framemtx[1]', '3f'),
            chunk_utils.FieldDef('phys.framemtx[2]', '3f')
        ])

        return chunk_utils.read_fields('Bone Entity (%d)' % bone_index, self.bigendian, field_defs, reader)
