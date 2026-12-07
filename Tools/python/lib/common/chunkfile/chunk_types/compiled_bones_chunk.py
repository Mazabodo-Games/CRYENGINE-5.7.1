"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils, knownbonenames


bone_field_defs = ([
    chunk_utils.FieldDef('m_nControllerID', 'I', knownbonenames.getBoneInfoByCrc32),
    chunk_utils.FieldDef('m_PhysInfo[0].nPhysGeom', 'i'),
    chunk_utils.FlagsDef('m_PhysInfo[0].flags', 'I', ['angle0_locked', 'angle1_locked', 'angle2_locked', 'angle0_limit_reached', 'angle1_limit_reached', 'angle2_limit_reached', 'angle0_auto_kd', 'angle1_auto_kd', 'angle2_auto_kd', 'joint_no_gravity', 'joint_isolated_accelerations', 'joint_expand_hinge', 'angle0_gimbal_locked', 'angle1_gimbal_locked', 'angle2_gimbal_locked', 'joint_dashpot_reached', 'joint_ignore_impulses']),
    chunk_utils.FieldDef('m_PhysInfo[0].min', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[0].max', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[0].spring_angle', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[0].spring_tension', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[0].damping', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[0].framemtx[0]', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[0].framemtx[1]', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[0].framemtx[2]', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[1].nPhysGeom', 'i'),
    chunk_utils.FlagsDef('m_PhysInfo[1].flags', 'I', ['angle0_locked', 'angle1_locked', 'angle2_locked', 'angle0_limit_reached', 'angle1_limit_reached', 'angle2_limit_reached', 'angle0_auto_kd', 'angle1_auto_kd', 'angle2_auto_kd', 'joint_no_gravity', 'joint_isolated_accelerations', 'joint_expand_hinge', 'angle0_gimbal_locked', 'angle1_gimbal_locked', 'angle2_gimbal_locked', 'joint_dashpot_reached', 'joint_ignore_impulses']),
    chunk_utils.FieldDef('m_PhysInfo[1].min', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[1].max', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[1].spring_angle', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[1].spring_tension', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[1].damping', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[1].framemtx[0]', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[1].framemtx[1]', '3f'),
    chunk_utils.FieldDef('m_PhysInfo[1].framemtx[2]', '3f'),
    chunk_utils.FieldDef('m_fMass', 'f'),
    chunk_utils.FieldDef('m_DefaultW2B[0]', '4f'),
    chunk_utils.FieldDef('m_DefaultW2B[1]', '4f'),
    chunk_utils.FieldDef('m_DefaultW2B[2]', '4f'),
    chunk_utils.FieldDef('m_DefaultB2W[0]', '4f'),
    chunk_utils.FieldDef('m_DefaultB2W[1]', '4f'),
    chunk_utils.FieldDef('m_DefaultB2W[2]', '4f'),
    chunk_utils.FieldDef('m_arrBoneName', '256s', chunk_utils.null_termin),
    chunk_utils.FieldDef('m_nLimbId', 'i'),
    chunk_utils.FieldDef('m_nOffsetParent', 'i'),
    chunk_utils.FieldDef('m_numChildren', 'I'),
    chunk_utils.FieldDef('m_nOffsetChildren', 'i')
])


class CompiledBonesChunk(Chunk):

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

        num_bones = (len(self.data) - chunk_utils.get_fields_size(header_field_defs)) / chunk_utils.get_fields_size(bone_field_defs)
        for bone_index in range(num_bones):
            self.read_bone(reader, bone_index).format(pos)

    def read_bone(self, reader, bone_index):
        return chunk_utils.read_fields('Bone Name (%d)' % bone_index, self.bigendian, bone_field_defs, reader)
