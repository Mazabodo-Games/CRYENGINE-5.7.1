"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class GlobalAnimationHeaderCafChunk(Chunk):

    def format(self, pos):

        if self.version != 0x0971:
            raise VersionError

        reader = DataReader(self.data)

        header = self.read_header(reader)
        header.format(pos)

    def read_header(self, reader):
        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('m_Flags', 'I'),
            chunk_utils.FieldDef('m_FilePath', '256s', chunk_utils.null_termin),
            chunk_utils.FieldDef('m_FilePathCRC32', 'I'),
            chunk_utils.FieldDef('m_FilePathDBACRC32', 'I'),
            chunk_utils.FieldDef('m_LHeelStart,m_LHeelEnd', '2f'),
            chunk_utils.FieldDef('m_LToe0Start,m_LToe0End', '2f'),
            chunk_utils.FieldDef('m_RHeelStart,m_RHeelEnd', '2f'),
            chunk_utils.FieldDef('m_RToe0Start,m_RToe0End', '2f'),
            chunk_utils.FieldDef('m_fStartSec', 'f'),
            chunk_utils.FieldDef('m_fEndSec', 'f'),
            chunk_utils.FieldDef('m_fTotalDuration', 'f'),
            chunk_utils.FieldDef('m_nControllers', 'I'),
            chunk_utils.FieldDef('m_StartLocation(quat)', '4f'),
            chunk_utils.FieldDef('m_StartLocation(pos)', '3f'),
            chunk_utils.FieldDef('m_LastLocatorKey(quat)', '4f'),
            chunk_utils.FieldDef('m_LastLocatorKey(pos)', '3f'),
            chunk_utils.FieldDef('m_vVelocity', '3f'),
            chunk_utils.FieldDef('m_fDistance', 'f'),
            chunk_utils.FieldDef('m_fSlope', 'f'),
            chunk_utils.FieldDef('m_fTurnSpeed', 'f'),
            chunk_utils.FieldDef('m_fAssetTurn', 'f'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)
