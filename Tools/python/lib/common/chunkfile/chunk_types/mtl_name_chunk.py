"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class MtlNameChunk(Chunk):

    def format(self, pos):
        header, physicalized, submat_physicalize_types, submaterials = self.get_data_objects()
        header.format(pos)
        if physicalized is not None:
            physicalized.format(pos)
        for sub_phys_type in submat_physicalize_types:
            sub_phys_type.format(pos)
        for submat in submaterials:
            submat.format(pos)

    def get_data_objects(self):
        reader, header = self.get_reader_header()
        physicalized = None
        submat_physicalize_types = []
        submaterials = []

        num_submaterials = header.find_field('nSubMaterials').value
        if num_submaterials <= 0:
            physicalized = self.read_submaterial(reader, 'physicalizeType')
        else:
            for i in range(num_submaterials):
                submat_physicalize_types.append(self.read_submaterial(reader, 'submatPhysicalizeType[%i]' % i))
            if reader.get_remaining_size() <= 0:
                print('')
                print('Submaterial names are not stored')
            else:
                for index in range(num_submaterials):
                    submaterials.append(self.read_name(reader, 'submatName[{0}]'.format(index)))

        return header, physicalized, submat_physicalize_types, submaterials

    def read_header_800(self, reader):
        field_defs = [
            chunk_utils.FieldDef('MTL_NAME_CHUNK_DESC_0800', None),
            chunk_utils.FieldDef('', None)
        ]

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FlagsDef('flags1', 'I', ['FLAG_MULTI_MATERIAL', 'FLAG_SUB_MATERIAL', 'FLAG_SH_COEFFS', 'FLAG_SH_2SIDED', 'FLAG_SH_AMBIENT']),
            chunk_utils.FieldDef('flags2', 'i'),
            chunk_utils.FieldDef('name', '128s', chunk_utils.strz_add_quotes),
            chunk_utils.EnumDef('nPhysicalizeType', 'I', {
                0xFFFFFFFF: 'PHYS_GEOM_TYPE_NONE',
                0: 'PHYS_GEOM_TYPE_DEFAULT(old)',
                1: 'PHYS_GEOM_TYPE_NO_COLLIDE(old)',
                2: 'PHYS_GEOM_TYPE_OBSTRUCT(old)',
                0x1000: 'PHYS_GEOM_TYPE_DEFAULT',
                0x1001: 'PHYS_GEOM_TYPE_NO_COLLIDE',
                0x1002: 'PHYS_GEOM_TYPE_OBSTRUCT',
                0x1100: 'PHYS_GEOM_TYPE_DEFAULT_PROXY'}),
            chunk_utils.FieldDef('nSubMaterials', 'i'),
            chunk_utils.FieldDef('nSubMatChunkId', '32i'),
            chunk_utils.FieldDef('nAdvancedDataChunkId', 'i'),
            chunk_utils.FieldDef('sh_opacity', 'f'),
            chunk_utils.FieldDef('reserve', '128s', chunk_utils.hex_dump)
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_header_802(self, reader):
        field_defs = [
            chunk_utils.FieldDef('MTL_NAME_CHUNK_DESC_0802', None),
            chunk_utils.FieldDef('', None)]

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('name', '128s', chunk_utils.strz_add_quotes),
            chunk_utils.FieldDef('nSubMaterials', 'i'),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_submaterial(self, reader, name):

        field_defs = ([
            chunk_utils.EnumDef(name, 'I', {
                0xFFFFFFFF: 'PHYS_GEOM_TYPE_NONE',
                0x1000: 'PHYS_GEOM_TYPE_DEFAULT',
                0x1001: 'PHYS_GEOM_TYPE_NO_COLLIDE',
                0x1002: 'PHYS_GEOM_TYPE_OBSTRUCT',
                0x1100: 'PHYS_GEOM_TYPE_DEFAULT_PROXY'})
        ])

        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def read_name(self, reader, name):
        term = reader.find('\0')
        if term < 0:
            fmt = ''
        else:
            fmt = '{0}s'.format(term - reader.position + 1)
        return chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef(name, fmt, chunk_utils.strz_add_quotes)], reader)

    def read_names(self, reader, num_submaterials):
        term = reader.find('\0')
        if term < 0:
            fmt = ''
        else:
            fmt = '{0}s'.format(term - reader.position + 1)

        field_defs = [chunk_utils.FieldDef('submatName[%i]' % i, fmt, chunk_utils.strz_add_quotes)
                      for i in range(num_submaterials)]
        return chunk_utils.read_fields(None, self.bigendian, field_defs, reader)

    def get_reader_header(self):
        if self.version == 0x800:
            reader = DataReader(self.data)
            header = self.read_header_800(reader)
        elif self.version == 0x802:
            reader = DataReader(self.data)
            header = self.read_header_802(reader)
        else:
            raise VersionError
        return reader, header
