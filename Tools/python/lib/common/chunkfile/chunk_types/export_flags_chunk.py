"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


FLAGS = ['MERGE_ALL_NODES', 'HAVE_AUTO_LODS', 'USE_CUSTOM_NORMALS',
         'WANT_F32_VERTICES', 'EIGHT_WEIGHTS_PER_VERTEX', 'MAKE_VCLOTH']


class ExportFlagsChunk(Chunk):

    def format(self, pos):
        _, header = self._get_reader_header()
        header.format(pos)

    def read_header(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FlagsDef('flags', 'I', FLAGS),
            chunk_utils.FieldDef('rc_version', '4I'),
            chunk_utils.FieldDef('rc_version_string', '16s', chunk_utils.strz_add_quotes),
            chunk_utils.FieldDef('assetAuthorTool', 'I', hex),
            chunk_utils.FieldDef('authorToolVersion', 'I'),
            chunk_utils.FieldDef('reserved', '120s', chunk_utils.hex_dump),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def _get_reader_header(self):
        if self.version == 0x1:
            reader = DataReader(self.data)
            header = self.read_header(reader)
            return reader, header
        else:
            raise VersionError

    def get_data(self):
        _, header = self._get_reader_header()
        if header.fields[0].field_def.name == 'flags':
            field_index = 0
        elif header.fields[0].field_def.name == 'ChunkHeader:':
            field_index = 6

        data_dict = dict([(name, header.fields[field_index].flag_set(name)) for name in FLAGS])
        for field in header.fields[field_index + 1:]:
            if field.field_def.format.endswith('s'):
                data_dict[field.field_def.name] = chunk_utils.strz(field.value)
            else:
                data_dict[field.field_def.name] = field.value
        return data_dict
