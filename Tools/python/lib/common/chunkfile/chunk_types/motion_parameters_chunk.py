"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class MotionParametersChunk(Chunk):

    def format(self, pos):

        if self.version == 0x0925:

            reader = DataReader(self.data)

            header = self.read_header(reader)
            header.format(pos)

        else:
            raise VersionError

    def read_header(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('assetFlags', 'i', hex),
            chunk_utils.FieldDef('compression', 'i'),
            chunk_utils.FieldDef('ticksPerFrame', 'i'),
            chunk_utils.FieldDef('secsPerTick', 'f'),
            chunk_utils.FieldDef('start', 'i'),
            chunk_utils.FieldDef('end', 'i'),
            chunk_utils.FieldDef('moveSpeed', 'f'),
            chunk_utils.FieldDef('turnSpeed', 'f'),
            chunk_utils.FieldDef('assetTurn', 'f'),
            chunk_utils.FieldDef('distance', 'f'),
            chunk_utils.FieldDef('slope', 'f'),
            chunk_utils.FieldDef('startLocation_quat', '4f'),
            chunk_utils.FieldDef('startLocation_pos', '3f'),
            chunk_utils.FieldDef('lastLocation_quat', '4f'),
            chunk_utils.FieldDef('lastLocation_pos', '3f'),
            chunk_utils.FieldDef('LHeel', '2f'),
            chunk_utils.FieldDef('LToe', '2f'),
            chunk_utils.FieldDef('RHeel', '2f'),
            chunk_utils.FieldDef('RToe', '2f'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def get_data(self):
        reader = DataReader(self.data)
        header = self.read_header(reader)
        data_dict = {}
        for field in header.fields[6:]:
            data_dict[field.field_def.name] = field.value
        return data_dict
