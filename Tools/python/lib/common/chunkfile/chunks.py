"""
Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
import chunk
import importlib


chunk_types = (
    ('Mesh', 0xCCCC0000, 0x1000,),
    ('Helper', 0xCCCC0001, 0x1001,),
    ('VertAnim', 0xCCCC0002, 0x1002,),
    ('BoneAnim', 0xCCCC0003, 0x1003,),
    ('GeomNameList', 0xCCCC0004, 0x1004,),  # obsolete
    ('BoneNameList', 0xCCCC0005, 0x1005,),
    ('MtlList', 0xCCCC0006, 0x1006,),  # obsolete
    ('MRM', 0xCCCC0007, 0x1007,),  # obsolete
    ('SceneProps', 0xCCCC0008, 0x1008,),
    ('Light', 0xCCCC0009, 0x1009,),
    ('PatchMesh', 0xCCCC000A, 0x100A,),  # not implemented
    ('Node', 0xCCCC000B, 0x100B,),
    ('Mtl', 0xCCCC000C, 0x100C,),
    ('Controller', 0xCCCC000D, 0x100D,),
    ('Timing', 0xCCCC000E, 0x100E,),
    ('BoneMesh', 0xCCCC000F, 0x100F,),
    ('BoneLightBinding', 0xCCCC0010, 0x1010,),  # describes the lights binded to bones
    ('MorphTarget', 0xCCCC0011, 0x1011,),  # describes a morph target of a mesh chunk
    ('BoneInitialPos', 0xCCCC0012, 0x1012,),  # describes the initial position (4x3 matrix) of each bone; just an array of 4x3 matrices
    ('SourceInfo', 0xCCCC0013, 0x1013,),  # describes the source from which the cgf was exported: source max file, machine and user
    ('MtlName', 0xCCCC0014, 0x1014,),  # material name
    ('ExportFlags', 0xCCCC0015, 0x1015,),  # Special export flags.
    ('DataStream', 0xCCCC0016, 0x1016,),  # Stream data.
    ('MeshSubsets', 0xCCCC0017, 0x1017,),  # Array of mesh subsets.
    ('MeshPhysicsData', 0xCCCC0018, 0x1018,),  # Physicalized mesh data.
    ('JointHierarchy', 0xCCCC0019, 0x1019,),  # joint hierarchy information for i_caf files

    # new compiled chunks for characters
    ('CompiledBones', 0xACDC0000, 0x2000,),
    ('CompiledPhysicalBones', 0xACDC0001, 0x2001,),
    ('CompiledMorphTargets', 0xACDC0002, 0x2002,),
    ('CompiledPhysicalProxy', 0xACDC0003, 0x2003,),
    ('CompiledIntFaces', 0xACDC0004, 0x2004,),
    ('CompiledIntSkinVertices', 0xACDC0005, 0x2005,),
    ('CompiledExt2intMap', 0xACDC0006, 0x2006,),

    ('BreakablePhysics', 0xAAFC0000, 0x3000,),
    ('FaceMap', 0xAAFC0001, 0x3001,),
    ('MotionParameters', 0xAAFC0002, 0x3002,),  # speed & distance information
    ('ChunkType_FootPlantInfo', 0xAAFC0003, 0x3003,),  # footplant information
    ('CompiledBoneBoxes', 0xAAFC0004, 0x3004,),
    ('FoliageInfo', 0xAAFC0005, 0x3005,),
    ('Timestamp', 0xAAFC0006, 0x3006,),
    ('GlobalAnimationHeaderAim', 0xAAFC0008, 0x3008,),
    ('GlobalAnimationHeaderCaf', 0xAAFC0007, 0x3007,),
)


def get_possible_chunk_module_names(name):
    # A word starts from an upper-case letter
    word_starts = []
    if not name or not name[0].isupper():
        word_starts.append(0)
    word_starts.extend([i for i in range(len(name)) if name[i].isupper()])
    word_starts.append(len(name))

    tmp = ""
    for i in range(len(word_starts) - 1):
        tmp += name[word_starts[i]:word_starts[i + 1]].lower()
        tmp += '_'

    return (
        'chunkfile.chunk_types.' + tmp + 'chunk',
        'chunkfile.chunk_types.' + name.lower() + '_chunk',
    )


def get_chunk_class(name):
    class_name = name + 'Chunk'
    for module_name in get_possible_chunk_module_names(name):
        try:
            module = importlib.import_module(module_name)
        except ImportError:
            continue
        attr = getattr(module, class_name)
        if attr:
            # print "Found chunk class {0} in {1}".format(class_name, module_name)
            return attr
    # print "Chunk class {0} is not found".format(class_name)
    return None


def create_chunk_typecode_to_class_map():
    m = {}
    for name, type_code1, type_code2 in chunk_types:
        attr = get_chunk_class(name)
        if attr:
            m[type_code1] = attr
            m[type_code2] = attr
    return m


def create_chunk_typecode_to_name_map():
    m = {}
    for name, type_code1, type_code2 in chunk_types:
        m[type_code1] = name
        m[type_code2] = name
    return m


def get_chunk_name_by_typecode(typecode):
    return chunk_typecode_to_name_map.get(
        typecode, '[UNKNOWN CHUNK TYPE: 0x%08x]' % typecode)


chunk_typecode_to_class_map = create_chunk_typecode_to_class_map()
chunk_typecode_to_name_map = create_chunk_typecode_to_name_map()


def create_chunk(id_, typecode, version, bigendian, withoutheader, data):
    name = get_chunk_name_by_typecode(typecode)
    try:
        c = chunk_typecode_to_class_map[typecode](
            name, id_, typecode, version, bigendian, withoutheader, data)
    except KeyError:
        c = chunk.Chunk(name, id_, typecode, version, bigendian, withoutheader, data)

    try:
        c.name += ' (%s)' % c.get_name_extras()
    except AttributeError:
        pass
    return c


if __name__ == '__main__':

    print('chunk_types: %i' % len(chunk_types))
    print('chunk_typecode_to_class_map: %i' % len(chunk_typecode_to_class_map))
    print('chunk_typecode_to_name_map: %i' % len(chunk_typecode_to_name_map))
    k = set(chunk_typecode_to_name_map).difference(chunk_typecode_to_class_map.keys())
    no_classes = sorted(set([n for n, t0, t1 in chunk_types if t0 in k or t1 in k]))
    print('No classes found for:\n  %s' % ',\n  '.join(no_classes))
