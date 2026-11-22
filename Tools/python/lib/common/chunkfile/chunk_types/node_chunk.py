"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class NodeChunk(Chunk):

    def format(self, pos):

        if self.version == 0x823 or self.version == 0x824:
            reader = DataReader(self.data)
            header = self.read_header(reader)
            header.format(pos)
            prop_str_len = header.find_field('PropStrLen').value
            prop_str = reader.read(prop_str_len)
            print(prop_str)
        else:
            raise VersionError

    def get_props(self):
        reader = DataReader(self.data)
        header = self.read_header(reader)
        prop_str_len = header.find_field('PropStrLen').value
        prop_str = reader.read(prop_str_len)
        return prop_str

    def get_node_name(self):
        reader = DataReader(self.data)
        header = self.read_header(reader)
        name = header.find_field('name').value
        return name

    def get_node_pos(self):
        reader = DataReader(self.data)
        header = self.read_header(reader)
        pos = header.find_field('pos').value
        return pos

    def read_header(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('name', '64s', chunk_utils.strz_add_quotes),

            chunk_utils.FieldDef('ObjectID', 'i'),
            chunk_utils.FieldDef('ParentID', 'i'),
            chunk_utils.FieldDef('nChildren', 'i'),
            chunk_utils.FieldDef('MatID', 'i'),
        ))

        if self.version == 0x823:
            field_defs.extend((
                chunk_utils.FieldDef('IsGroupHead', 'b'),
                chunk_utils.FieldDef('IsGroupMember', 'b'),
                chunk_utils.FieldDef('_padding_', '2B', chunk_utils.hex_dump),
            ))
        else:
            field_defs.extend((
                chunk_utils.FieldDef('_obsoleteA_', '4b'),
            ))

        field_defs.extend((
            chunk_utils.FieldDef('tm[0]', '4f'),
            chunk_utils.FieldDef('tm[1]', '4f'),
            chunk_utils.FieldDef('tm[2]', '4f'),
            chunk_utils.FieldDef('tm[3]', '4f'),
        ))

        if self.version == 0x823:
            field_defs.extend((
                chunk_utils.FieldDef('pos', '3f'),
                chunk_utils.FieldDef('rot', '4f'),
                chunk_utils.FieldDef('scl', '3f'),
            ))
        else:
            field_defs.extend((
                chunk_utils.FieldDef('_obsoleteB_', '3f'),
                chunk_utils.FieldDef('_obsoleteC_', '4f'),
                chunk_utils.FieldDef('_obsoleteD_', '3f'),
            ))

        field_defs.extend((
            chunk_utils.FieldDef('pos_cont_id', 'i'),
            chunk_utils.FieldDef('rot_cont_id', 'i'),
            chunk_utils.FieldDef('scl_cont_id', 'i'),

            chunk_utils.FieldDef('PropStrLen', 'i'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_bone(self, reader, bone_index):

        field_defs = ([
            chunk_utils.FieldDef('transform row 1', '3f'),
            chunk_utils.FieldDef('transform row 2', '3f'),
            chunk_utils.FieldDef('transform row 3', '3f'),
            chunk_utils.FieldDef('transform row 4', '3f')
        ])

        return chunk_utils.read_fields('Bone Initial Transform (%d)' % bone_index, self.bigendian, field_defs, reader)
