"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class BoneNameListChunk(Chunk):

    def format(self, pos):
        read_header_func, read_bone_func, num_entries_attr = self._get_func_versions()

        reader = DataReader(self.data)
        header = read_header_func(reader)
        header.format(pos)
        num_bones = header.find_field(num_entries_attr).value
        for bone_index in range(num_bones):
            read_bone_func(reader, bone_index).format(pos)

    def _get_func_versions(self):
        if self.version == 0x744:
            return self.read_header, self.read_bone, 'nEntities'
        elif self.version == 0x745:
            return self.read_header_745, self.read_packed_bone, 'numEntities'
        else:
            raise VersionError

    def read_header(self, reader):
        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('nEntities', 'I'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_header_745(self, reader):
        field_defs = ([chunk_utils.FieldDef('numEntities', 'I')])

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_bone(self, reader, bone_index):

        field_defs = ([
            chunk_utils.FieldDef('name', '64s'),
        ])

        return chunk_utils.read_fields('Bone Name (%d)' % bone_index, self.bigendian, field_defs, reader)

    def read_packed_bone(self, reader, bone_index):
        term = reader.find('\0')
        if term < 0:
            fmt = ''
        else:
            fmt = '{0}s'.format(term - reader.position + 1)
        return chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef('boneName[{0}]'.format(bone_index), fmt, chunk_utils.strz_add_quotes)], reader)

    def get_data(self):
        read_header_func, read_bone_func, num_entries_attr = self._get_func_versions()
        reader = DataReader(self.data)
        header = read_header_func(reader)
        num_bones = header.find_field(num_entries_attr).value
        bones = []
        for bone_index in range(num_bones):
            data_obj = read_bone_func(reader, bone_index)
            if len(data_obj.fields) != 1:
                print('num fields != 1!')
            field = data_obj.fields[0]
            bones.append((field.field_def.name, chunk_utils.strz(field.value)))
        return bones
