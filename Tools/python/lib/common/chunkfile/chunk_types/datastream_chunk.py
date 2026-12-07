"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils
import copy


class DataStreamChunk(Chunk):

    typeDefEntries = ([
        ('CGF_STREAM_POSITIONS', ('Position', [])),
        ('CGF_STREAM_NORMALS', ('Normal', [chunk_utils.FieldDef('normal', '3f')])),
        ('CGF_STREAM_TEXCOORDS', ('UV', [chunk_utils.FieldDef('uv', '2f')])),
        ('CGF_STREAM_COLORS', ('Color', [chunk_utils.FieldDef('rgba', '4B', chunk_utils.hex_list)])),
        ('CGF_STREAM_COLORS2', ('Color 2', [chunk_utils.FieldDef('rgba', '4B', chunk_utils.hex_list)])),
        ('CGF_STREAM_INDICES', ('Index', [])),
        ('CGF_STREAM_TANGENTS', ('Tangent', [chunk_utils.FieldDef('Tangent', '4h', chunk_utils.normalizedint16_to_str), chunk_utils.FieldDef('Binormal', '4h', chunk_utils.normalizedint16_to_str)])),
        ('CGF_STREAM_SHCOEFFS', ('SH Coeff', [chunk_utils.FieldDef('coeffs', '8B')])),
        ('CGF_STREAM_SHAPEDEFORMATION', ('Shape Deformation', [chunk_utils.FieldDef('thin', '3f'), chunk_utils.FieldDef('fat', '3f'), chunk_utils.FieldDef('index', 'I', hex)])),
        ('CGF_STREAM_BONEMAPPING', ('Bone Mapping', [])),
        ('CGF_STREAM_FACEMAP', ('Facemap', [chunk_utils.FieldDef('mapping', 'H')])),
        ('CGF_STREAM_VERT_MATS', ('Vert Mats', [chunk_utils.FieldDef('mat', 'I')])),
        ('CGF_STREAM_QTANGENTS', ('QTangent', [chunk_utils.FieldDef('TangentBinormal', '4h', chunk_utils.normalizedint16_to_str)])),
        ('CGF_STREAM_SKINDATA', ('Skin Data', [chunk_utils.FieldDef('bVolumetric', 'I'), chunk_utils.FieldDef('idx', '4I'), chunk_utils.FieldDef('w', '4f'), chunk_utils.FieldDef('matrix', '9f')])),
        ('CGF_STREAM_PS3EDGEDATA', ('PS3 Edge Data', [chunk_utils.FieldDef('data', 'B')])),
        ('CGF_STREAM_P3S_C4B_T2S', ('P3S_C4B_T2S', [chunk_utils.FieldDef('pos', '4H', chunk_utils.halffloat_to_str), chunk_utils.FieldDef('bgra', '4B', chunk_utils.hex_list), chunk_utils.FieldDef('uv', '2H', chunk_utils.halffloat_to_str)]))])
    typeDefs = dict(typeDefEntries)
    streamTypeStrings = [x for x, y in typeDefEntries]

    def get_name_extras(self):
        reader = DataReader(self.data)
        header = self.read_header(reader, self.streamTypeStrings)
        typeString = header.find_field('nStreamType').get_enum_string()
        prefix = 'CGF_STREAM_'
        if typeString.startswith(prefix):
            typeString = typeString[len(prefix):].lower()
        return typeString

    def format(self, pos):

        if self.version != 0x800:
            raise VersionError

        reader = DataReader(self.data)

        header = self.read_header(reader, self.streamTypeStrings)
        header.format(pos)

        typeString = header.find_field('nStreamType').get_enum_string()
        elementHeader, fieldDefs = self.typeDefs[typeString]
        fieldDefs = copy.deepcopy(fieldDefs)

        if elementHeader == 'Position':
            if header.find_field('nElementSize').value == 8:
                fieldDefs = [chunk_utils.FieldDef('pos', '4H', chunk_utils.halffloat_to_str)]
            else:
                fieldDefs = [chunk_utils.FieldDef('pos', '3f')]

        if elementHeader == 'Index':
            if header.find_field('nElementSize').value == 2:
                fieldDefs = [chunk_utils.FieldDef('index', 'H')]
            else:
                fieldDefs = [chunk_utils.FieldDef('index', 'I')]

        if elementHeader == 'Bone Mapping':
            if header.find_field('nElementSize').value == 8:
                fieldDefs = [chunk_utils.FieldDef('boneIDs', '4B'), chunk_utils.FieldDef('weights', '4B', chunk_utils.normalizeduint8_to_str)]
            else:
                fieldDefs = [chunk_utils.FieldDef('boneIDs', '4H'), chunk_utils.FieldDef('weights', '4B', chunk_utils.normalizeduint8_to_str)]

        fieldNames = [fd.name for fd in fieldDefs]

        elementCount = header.find_field('nCount').value
        for elementIndex in range(elementCount):
            for i in range(len(fieldDefs)):
                fieldDefs[i].name = fieldNames[i] + '[{0}]'.format(elementIndex)
            chunk_utils.read_fields(None, self.bigendian, fieldDefs, reader).format(pos)

    def read_header(self, reader, type_strings):

        field_defs = []

        if not self.withoutheader:
            chunk_utils.add_chunk_header_fields(field_defs)

        field_defs.extend((
            chunk_utils.FieldDef('nFlags', 'i', hex),
            chunk_utils.EnumDef('nStreamType', 'i', type_strings),

            chunk_utils.FieldDef('nCount', 'i'),
            chunk_utils.FieldDef('nElementSize', 'i'),
            chunk_utils.FieldDef('reserved', '8s', chunk_utils.hex_dump),
        ))

        return chunk_utils.read_fields('', self.bigendian, field_defs, reader)

    def get_stream_type(self):
        reader = DataReader(self.data)
        header = self.read_header(reader, self.streamTypeStrings)
        return header.find_field('nStreamType').value

    def get_count(self):
        reader = DataReader(self.data)
        header = self.read_header(reader, self.streamTypeStrings)
        return header.find_field('nCount').value
