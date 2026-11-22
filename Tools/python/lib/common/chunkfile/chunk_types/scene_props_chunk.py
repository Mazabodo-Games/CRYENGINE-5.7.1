"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class ScenePropsChunk(Chunk):

    def format(self, pos):
        reader, header = self._get_reader_header()
        header.format(pos)

        for i in range(header.find_field('propCount').value):
            r = chunk_utils.read_fields(
                None, self.bigendian,
                [chunk_utils.FieldDef('name[{0}]'.format(i), '32s',
                                      chunk_utils.strz_add_quotes),
                 chunk_utils.FieldDef('value[{0}]'.format(i), '64s',
                                      chunk_utils.strz_add_quotes)],
                reader)
            r.format(pos)

    def read_header(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('propCount', 'i'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def _get_reader_header(self):
        if self.version != 0x744:
            raise VersionError
        reader = DataReader(self.data)
        header = self.read_header(reader)
        return reader, header

    def get_data(self):
        reader, header = self._get_reader_header()
        data_dict = {}
        for _i in range(header.find_field('propCount').value):
            data_obj = chunk_utils.read_fields(
                None, self.bigendian,
                [chunk_utils.FieldDef('k', '32s', chunk_utils.strz),
                 chunk_utils.FieldDef('v', '64s', chunk_utils.strz)],
                reader)
            nmefield = data_obj.fields[0]
            valfield = data_obj.fields[1]
            _value = valfield.field_def.value_str(valfield.value)
            try:
                value = int(_value)
            except ValueError:
                try:
                    value = float(_value)
                except ValueError:
                    value = _value

            data_dict[nmefield.field_def.value_str(nmefield.value)] = value
        return data_dict
