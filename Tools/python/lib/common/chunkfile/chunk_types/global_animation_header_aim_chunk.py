"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class GlobalAnimationHeaderAimChunk(Chunk):

    def format(self, pos):

        if self.version != 0x0970:
            raise VersionError

        reader = DataReader(self.data)

        header = self.read_header(reader)
        header.format(pos)

        print("parsing of remaining data is not implemented yet")

    def read_header(self, reader):
        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('m_Flags', 'I'),
            chunk_utils.FieldDef('m_FilePath', '256s', chunk_utils.null_termin),
            chunk_utils.FieldDef('m_FilePathCRC32', 'I'),
            chunk_utils.FieldDef('m_fStartSec', 'f'),
            chunk_utils.FieldDef('m_fEndSec', 'f'),
            chunk_utils.FieldDef('m_fTotalDuration', 'f'),
            chunk_utils.FieldDef('m_AnimTokenCRC32', 'I'),
            chunk_utils.FieldDef('m_nExist', 'I'),
            chunk_utils.FieldDef('m_MiddleAimPoseRot(quat)', '4f'),
            chunk_utils.FieldDef('m_MiddleAimPose(quat)', '4f'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)
