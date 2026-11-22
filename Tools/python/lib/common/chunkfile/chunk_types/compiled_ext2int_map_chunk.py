"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils
import struct


class CompiledExt2intMapChunk(Chunk):

    def format(self, pos):

        if self.version != 0x800:
            raise VersionError

        reader = DataReader(self.data)

        header_field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(header_field_defs)

        if len(header_field_defs) > 0:
            header = chunk_utils.read_fields('', self.bigendian, header_field_defs, reader)
            header.format(pos)
            num_items = (len(self.data) - chunk_utils.get_fields_size(header_field_defs)) / struct.calcsize('H')
        else:
            num_items = len(self.data) / struct.calcsize('H')

        print('Count: {0}'.format(num_items))

        for item_index in range(num_items):
            self.read_item(reader, item_index).format(pos)

    def read_item(self, reader, item_index):
        return chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef('ext2int[{0}]'.format(item_index), 'H')], reader)
