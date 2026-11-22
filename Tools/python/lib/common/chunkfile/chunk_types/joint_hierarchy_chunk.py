"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils, knownbonenames


class JointHierarchyChunk(Chunk):

    def format(self, pos):

        if self.version != 0x290:
            raise VersionError

        reader = DataReader(self.data)

        header = self.read_header(reader)
        header.format(pos)
        num_joints = header.find_field('nJoints').value
        for joint_entity_index in range(num_joints):
            self.read_joint(reader, joint_entity_index).format(pos)

    def read_header(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('nJoints', 'i'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_joint(self, reader, joint_entity_index):

        field_defs = ([
            chunk_utils.FieldDef('controllerId', 'I', knownbonenames.getBoneInfoByCrc32),
            chunk_utils.FieldDef('parentIndex', 'i'),
            chunk_utils.FieldDef('childrenCount', 'i'),
        ])

        return chunk_utils.read_fields('Joint Hierarchy Entity (%d)' % joint_entity_index, self.bigendian, field_defs, reader)
