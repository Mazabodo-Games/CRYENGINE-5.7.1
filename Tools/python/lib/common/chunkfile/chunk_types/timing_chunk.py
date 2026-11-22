"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class TimingChunk(Chunk):

    def format(self, pos):
        _, header = self.get_reader_header()
        header.format(pos)

    def read_header(self, reader):
        field_defs = []

        # warning! self.withoutheader = True might break the values!!!
        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('SecsPerTick', 'f'),
            chunk_utils.FieldDef('TicksPerFrame', 'i'),
            chunk_utils.FieldDef('global_range.name', '32s', chunk_utils.strz_add_quotes),
            chunk_utils.FieldDef('global_range.start', 'i'),
            chunk_utils.FieldDef('global_range.end', 'i'),
            chunk_utils.FieldDef('nSubRanges', 'i'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def get_reader_header(self):
        if self.version == 0x918:
            reader = DataReader(self.data)
            header = self.read_header(reader)
            return reader, header
        else:
            raise VersionError

    def get_data(self):
        _, header = self.get_reader_header()

        data_dict = {}
        for field in header.fields[6:]:
            if field.field_def.format == '32s':
                data_dict[field.field_def.name] = chunk_utils.strz(field.value)
            else:
                data_dict[field.field_def.name] = field.value

        return data_dict
