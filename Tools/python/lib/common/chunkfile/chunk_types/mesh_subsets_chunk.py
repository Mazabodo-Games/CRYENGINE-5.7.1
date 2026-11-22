"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class MeshSubsetsChunk(Chunk):

    def format(self, pos):

        if self.version == 0x800:

            reader = DataReader(self.data)

            header = self.read_header_800(reader)
            header.format(pos)
            hasDecompMatrices = header.find_field('flags').flag_set('SH_HAS_DECOMPR_MAT')
            hasBoneIndices = header.find_field('flags').flag_set('BONEINDICES')
            hasSubsetTexelDensity = header.find_field('flags').flag_set('HAS_SUBSET_TEXEL_DENSITY')
            subsetCount = header.find_field('nCount').value

            for subsetIndex in range(subsetCount):
                self.read_subset(reader, subsetIndex).format(pos)

            if hasDecompMatrices:
                for subsetIndex in range(subsetCount):
                    self.read_decomp_matrix(reader, subsetIndex).format(pos)

            if hasBoneIndices:
                for subsetIndex in range(subsetCount):
                    self.read_bone_indices(reader, subsetIndex).format(pos)

            if hasSubsetTexelDensity:
                for subsetIndex in range(subsetCount):
                    self.read_subset_texel_density(reader, subsetIndex).format(pos)

        else:
            raise VersionError

    def read_header_800(self, reader):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FlagsDef('flags', 'I', ['SH_HAS_DECOMPR_MAT', 'BONEINDICES', 'HAS_SUBSET_TEXEL_DENSITY']),
            chunk_utils.FieldDef('nCount', 'i'),
            chunk_utils.FieldDef('reserved', '8s', chunk_utils.hex_dump),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def read_subset(self, reader, index):

        field_defs = ([
            chunk_utils.FieldDef('nFirstIndexId', 'i'),
            chunk_utils.FieldDef('nNumIndices', 'i'),
            chunk_utils.FieldDef('nFirstVertId', 'i'),
            chunk_utils.FieldDef('nNumVerts', 'i'),
            chunk_utils.FieldDef('nMatID', 'i'),
            chunk_utils.FieldDef('fRadius', 'f'),
            chunk_utils.FieldDef('vCenter', '3f')
        ])

        return chunk_utils.read_fields('Mesh Subset (%d)' % index, self.bigendian, field_defs, reader)

    def read_decomp_matrix(self, reader, index):

        field_defs = ([
            chunk_utils.FieldDef('offset0', '4f'),
            chunk_utils.FieldDef('offset1', '4f'),
            chunk_utils.FieldDef('scale0', '4f'),
            chunk_utils.FieldDef('scale1', '4f')
        ])

        return chunk_utils.read_fields('Decompression Matrix (%d)' % index, self.bigendian, field_defs, reader)

    def read_bone_indices(self, reader, index):

        def format_index_array(indices):
            values = [x for x in indices]
            s = ''
            while values:
                s += '\n\t\t'
                for line in range(4):
                    if values:
                        val = values.pop(0)
                        s += '%-10s' % ('%u,' % val)
            return s

        field_defs = ([
            chunk_utils.FieldDef('numBoneIDs', 'I'),
            chunk_utils.FieldDef('arrBoneIDs', '128H', format_index_array)
        ])

        return chunk_utils.read_fields('Decompression Matrix (%d)' % index, self.bigendian, field_defs, reader)

    def read_subset_texel_density(self, reader, index):

        return chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef('texelDensity[{0}]'.format(index), 'f')], reader)
