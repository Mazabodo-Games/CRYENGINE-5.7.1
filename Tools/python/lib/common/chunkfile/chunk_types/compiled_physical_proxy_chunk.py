"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class CompiledPhysicalProxyChunk(Chunk):

    def format(self, pos):

        if self.version != 0x800:
            raise VersionError

        reader = DataReader(self.data)

        if not self.withoutheader:
            field_defs = []
            chunk_utils.add_chunk_header_fields(field_defs)
            header = chunk_utils.read_fields('', self.bigendian, field_defs, reader)
            header.format(pos)

        header = chunk_utils.read_fields('', self.bigendian, (chunk_utils.FieldDef('numPhysicalProxies', 'I'),), reader)
        header.format(pos)

        num_proxies = header.find_field('numPhysicalProxies').value

        if self.bigendian and num_proxies > 0xFFFF:
            num_proxies = (
                (((num_proxies >> 0) & 0xFF) << 24) +
                (((num_proxies >> 8) & 0xFF) << 16) +
                (((num_proxies >> 16) & 0xFF) << 8) +
                (((num_proxies >> 24) & 0xFF) << 0))
            print("Converting old broken little-endian numPhysicalProxies "
                  "to big-endian: numPhysicalProxies = {0}".format(num_proxies))

        for proxy_index in range(num_proxies):
            proxy_header = self.read_proxy_header(reader, proxy_index)
            proxy_header.format(pos)

            num_points = proxy_header.find_field('numPoints').value
            for point_index in range(num_points):
                self.read_point(reader, point_index).format(pos)

            num_indices = proxy_header.find_field('numIndices').value
            for index_index in range(num_indices):
                self.read_index(reader, index_index).format(pos)

            num_materials = proxy_header.find_field('numMaterials').value
            for material_index in range(num_materials):
                self.read_material(reader, material_index).format(pos)

    def read_proxy_header(self, reader, index):

        field_defs = ([
            chunk_utils.FieldDef('ChunkID', 'I'),
            chunk_utils.FieldDef('numPoints', 'I'),
            chunk_utils.FieldDef('numIndices', 'I'),
            chunk_utils.FieldDef('numMaterials', 'I')
        ])

        return chunk_utils.read_fields('SMeshPhysicalProxyHeader[%d]' % index, self.bigendian, field_defs, reader)

    def read_point(self, reader, index):
        return chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef('pos[{0}]'.format(index), '3f')], reader)

    def read_index(self, reader, index):
        return chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef('index[{0}]'.format(index), 'H')], reader)

    def read_material(self, reader, index):
        return chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef('material[{0}]'.format(index), 'B')], reader)
