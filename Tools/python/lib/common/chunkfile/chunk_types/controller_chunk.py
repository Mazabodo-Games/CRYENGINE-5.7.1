"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils, knownbonenames


def readHeader827(self, reader):
    field_defs = [
        chunk_utils.FieldDef('numKeys', 'i'),
        chunk_utils.FieldDef('nControllerId', 'I', knownbonenames.getBoneInfoByCrc32),
    ]
    return chunk_utils.read_fields('', self.bigendian, field_defs, reader)


def readHeader833(self, reader):
    return readHeader827(self, reader)


def readHeader826(self, reader, type_strings):
    field_defs = []

    if not self.withoutheader:
        chunk_utils.add_chunk_header_fields(field_defs)

    field_defs.extend((
        chunk_utils.EnumDef('type', 'i', type_strings),
        chunk_utils.FieldDef('nKeys', 'i'),
        chunk_utils.FlagsDef('flags', 'I', ['CTRL_ORT_CYCLE', 'CTRL_ORT_LOOP']),
        chunk_utils.FieldDef('nControllerId', 'I', knownbonenames.getBoneInfoByCrc32),
    ))

    return chunk_utils.read_fields('', self.bigendian, field_defs, reader)


def readCryKeyPos(self, reader, index):
    field_defs = [
        chunk_utils.FieldDef('vPos', '3f'),
    ]
    return chunk_utils.read_fields('CryKeyPos (%d)' % index, self.bigendian, field_defs, reader)


def readCryKeyPQLog(self, reader, index):
    field_defs = [
        chunk_utils.FieldDef('nTime', 'i'),
        chunk_utils.FieldDef('vPos', '3f'),
        chunk_utils.FieldDef('vRotLog', '3f'),
    ]
    return chunk_utils.read_fields('CryKeyPQLog (%d)' % index, self.bigendian, field_defs, reader)


def readCryKeyPQS(self, reader, index):
    field_defs = [
        chunk_utils.FieldDef('vPos', '3f'),
        chunk_utils.FieldDef('vRot', '4f'),
        chunk_utils.FieldDef('vScale', '3f')
    ]
    return chunk_utils.read_fields('CryKeyPQS (%d)' % index, self.bigendian, field_defs, reader)


def formatController826(self, pos):
    typeDefEntries = [
        ('CTRL_NONE', None),
        ('CTRL_CRYBONE', None),
        ('CTRL_LINEER1', None),
        ('CTRL_LINEER3', None),
        ('CTRL_LINEERQ ', None),
        ('CTRL_BEZIER1', None),
        ('CTRL_BEZIER3', None),
        ('CTRL_BEZIERQ', None),
        ('CTRL_TCB1', None),
        ('CTRL_TCB3', ('TCB3', [
            chunk_utils.FieldDef('time', 'i'),
            chunk_utils.FieldDef('BaseKey3', '3f'),
            chunk_utils.FieldDef('t', 'f'),
            chunk_utils.FieldDef('c', 'f'),
            chunk_utils.FieldDef('b', 'f'),
            chunk_utils.FieldDef('ein', 'f'),
            chunk_utils.FieldDef('eout', 'f')])),
        ('CTRL_TCBQ', ('TCBQ', [
            chunk_utils.FieldDef('time', 'i'),
            chunk_utils.FieldDef('BasekeyQ', '4f'),
            chunk_utils.FieldDef('t', 'f'),
            chunk_utils.FieldDef('c', 'f'),
            chunk_utils.FieldDef('b', 'f'),
            chunk_utils.FieldDef('ein', 'f'),
            chunk_utils.FieldDef('eout', 'f')])),
        ('CTRL_BSPLINE_2O', None),
        ('CTRL_BSPLINE_1O', None),
        ('CTRL_BSPLINE_2C', None),
        ('CTRL_BSPLINE_1C', None)
    ]
    typeDefs = dict(typeDefEntries)

    reader = DataReader(self.data)

    header = readHeader826(self, reader, [x for x, y in typeDefEntries])
    header.format(pos)

    typeString = header.find_field('type').get_enum_string()
    if typeString in typeDefs and typeDefs[typeString]:
        keyHeader, fieldDefs = typeDefs[typeString]
        count = header.find_field('nKeys').value
        for key in range(count):
            chunk_utils.read_fields('%s (%d)' % (keyHeader, key), self.bigendian, fieldDefs, reader).format(pos)


def formatController827(self, pos):
    reader = DataReader(self.data)
    header = readHeader827(self, reader)
    header.format(pos)

    elementCount = header.find_field('numKeys').value
    for i in range(elementCount):
        readCryKeyPQLog(self, reader, i).format(pos)


def formatController833(self, pos):
    reader = DataReader(self.data)
    header = readHeader833(self, reader)
    header.format(pos)

    elementCount = header.find_field('numKeys').value
    for i in range(elementCount):
        readCryKeyPQS(self, reader, i).format(pos)


def readHeader829(self, reader):
    field_defs = []

    if not self.withoutheader:
        chunk_utils.add_chunk_header_fields(field_defs)

    field_defs.extend((
        chunk_utils.FieldDef('nControllerId', 'I', knownbonenames.getBoneInfoByCrc32),
        chunk_utils.FieldDef('numRotationKeys', 'H'),
        chunk_utils.FieldDef('numPositionKeys', 'H'),
        chunk_utils.FieldDef('RotationFormat', 'B'),
        chunk_utils.FieldDef('RotationTimeFormat', 'B'),
        chunk_utils.FieldDef('PositionFormat', 'B'),
        chunk_utils.FieldDef('PositionKeysInfo', 'B'),
        chunk_utils.FieldDef('PositionTimeFormat', 'B'),
    ))

    return chunk_utils.read_fields('', self.bigendian, field_defs, reader)


def formatController829(self, pos):
    reader = DataReader(self.data)
    header = readHeader829(self, reader)
    header.format(pos)


def readHeader905(self, reader):
    field_defs = []

    if not self.withoutheader:
        chunk_utils.add_chunk_header_fields(field_defs)

    field_defs.extend((
        chunk_utils.FieldDef('numKeyPos', 'I'),
        chunk_utils.FieldDef('numKeyRot', 'I'),
        chunk_utils.FieldDef('numKeyTime', 'I'),
        chunk_utils.FieldDef('numAnims', 'I'),
    ))

    return chunk_utils.read_fields('', self.bigendian, field_defs, reader)


def formatController905(self, pos):
    reader = DataReader(self.data)
    header = readHeader905(self, reader)
    header.format(pos)
    print("proper data output is not implemented yet")


formaters = {
    0x826: formatController826,
    0x827: formatController827,
    0x833: formatController833,
    0x829: formatController829,
    0x905: formatController905,
}

head_readers = {
    0x826: readHeader826,
    0x827: readHeader827,
    0x833: readHeader833,
    0x829: readHeader829,
    0x905: readHeader905,
}


class ControllerChunk(Chunk):

    def format(self, pos):
        if self.version in formaters:
            formaters[self.version](self, pos)
        else:
            raise VersionError

    def read_controller_id(self):
        _reader, header = self.get_reader_header()
        try:
            return header.find_field('nControllerId').value
        except KeyError:
            pass

    def read_keys(self):
        if self.version == 0x827:
            reader = DataReader(self.data)
            header = readHeader827(self, reader)

            elementCount = header.find_field('numKeys').value
            return [readCryKeyPQLog(self, reader, i) for i in range(elementCount)]

        elif self.version == 0x833:
            reader = DataReader(self.data)
            header = readHeader833(self, reader)

            elementCount = header.find_field('numKeys').value
            return [readCryKeyPQS(self, reader, i) for i in range(elementCount)]

        else:
            return []

    def get_reader_header(self):
        reader = DataReader(self.data)
        header = head_readers[self.version](self, reader)
        return reader, header

    def get_keys_data(self):
        key_data_objs = self.read_keys()
        if not key_data_objs:
            return {}

        # get attributes once from first key
        attributes = [f.field_def.name for f in key_data_objs[0].fields]
        if self.version == 0x833:
            attributes.insert(0, 'index')

        key_list = []
        if self.version == 0x827:
            for data_obj in key_data_objs:
                key_list.append([field.value for field in data_obj.fields])
        elif self.version == 0x833:
            for i, data_obj in enumerate(key_data_objs):
                key_list.append([i] + [field.value for field in data_obj.fields])

        data_dict = dict(keys=key_list, attributes=attributes)
        return data_dict

    def get_data(self):
        data_dict = {}
        _reader, header = self.get_reader_header()

        fields = header.fields
        if 'ChunkHeader:' in header.name_field_map:
            fields = header.fields[6:]
        for field in fields:
            data_dict[field.field_def.name] = field.value
        return data_dict
