"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils

spine_field_defs = ([
    chunk_utils.FieldDef('nVtx', 'B'),
    chunk_utils.FieldDef('_paddingA_', '3s', chunk_utils.hex_dump),
    chunk_utils.FieldDef('len', 'f'),
    chunk_utils.FieldDef('navg', '3f'),
    chunk_utils.FieldDef('iAttachSpine', 'B'),
    chunk_utils.FieldDef('iAttachSeg', 'B'),
    chunk_utils.FieldDef('_paddingB_', '2s', chunk_utils.hex_dump)
])


class FoliageInfoChunk(Chunk):

    def format(self, pos):
        if self.version != 1:
            raise VersionError

        reader = DataReader(self.data)

        header_field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(header_field_defs)

        header_field_defs.extend((
            chunk_utils.FieldDef('nSpines', 'i'),
            chunk_utils.FieldDef('nSpineVtx', 'i'),
            chunk_utils.FieldDef('nSkinnedVtx', 'i'),
            chunk_utils.FieldDef('nBoneIds', 'i'),
        ))

        header = chunk_utils.read_fields('', self.bigendian, header_field_defs, reader)
        header.format(pos)

        n = header.find_field('nSpines').value
        for i in range(n):
            r = chunk_utils.read_fields('spine (%d)' % i, self.bigendian, spine_field_defs, reader)
            r.format(pos)

        n = header.find_field('nSpineVtx').value
        for i in range(n):
            r = chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef('spineVtx[{0}]'.format(i), '3f')], reader)
            r.format(pos)

        n = header.find_field('nSpineVtx').value
        for i in range(n):
            r = chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef('spineSegDim[{0}]'.format(i), '4f')], reader)
            r.format(pos)

        n = header.find_field('nSkinnedVtx').value
        for i in range(n):
            r = chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef('boneMapping[{0}].boneIDs'.format(i), '4B'), chunk_utils.FieldDef('boneMapping[{0}].weights'.format(i), '4B')], reader)
            r.format(pos)

        n = header.find_field('nBoneIds').value
        for i in range(n):
            r = chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef('chunkBoneIds[{0}]'.format(i), 'H')], reader)
            r.format(pos)
