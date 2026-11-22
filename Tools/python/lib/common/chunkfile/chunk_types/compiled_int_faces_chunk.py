"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from chunkfile.chunk import Chunk, VersionError, DataReader
from chunkfile import chunk_utils


class CompiledIntFacesChunk(Chunk):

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
            num_faces = (len(self.data) - chunk_utils.get_fields_size(header_field_defs)) / chunk_utils.struct.calcsize('3H')
        else:
            num_faces = len(self.data) / chunk_utils.struct.calcsize('3H')

        print('FaceCount: {0}'.format(num_faces))

        for face_index in range(num_faces):
            self.read_face(reader, face_index).format(pos)

    def read_face(self, reader, face_index):
        return chunk_utils.read_fields(None, self.bigendian, [chunk_utils.FieldDef('face[{0}]'.format(face_index), '3H')], reader)
