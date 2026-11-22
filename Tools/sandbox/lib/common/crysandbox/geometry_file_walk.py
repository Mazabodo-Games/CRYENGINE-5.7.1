"""
For easy browsing back and forth through geometry files this looks up
the siblings/neighbor files in a given files directory no matter if its
in a pak file or on your local disc.
"""
import os.path

import crypy.pakfile
from crypy import log

from crysandbox import sandbox_fix
sandbox = sandbox_fix.import_sandbox()


_GAME_FOLDER = None
_OBJ_PAKS_SCANNED = False
_DIGITS = ''.join(map(chr, list(range(48, 58))))


def next():
    """On selected objects changes the geometry file to the next one in the list."""
    _main(1)


def previous():
    """On selected objects changes the geometry file to the previous one in the list."""
    _main(-1)


def _main(amount=1):
    objects = sandbox.selection.get_object_names()
    if len(objects) != 1:
        log.error('Select exactly ONE entity')
        return

    entity = objects[0]
    if _name_test(entity) is False:
        return

    geometry_file = sandbox.entity.get_geometry_file(entity)
    if not geometry_file.lower().endswith('.cgf'):
        log.error('Selected entity has no CGF!')
        return

    geometry_dir = os.path.dirname(geometry_file).replace('\\', '/')
    siblings = _get_sibling_asset_files(geometry_file)

    num_siblings = len(siblings)
    if num_siblings <= 1:
        log.error('\nBrush has no siblings to walk through. (%s)' % geometry_dir)
        return

    # find the current one and process from there
    try:
        i = siblings.index(os.path.basename(geometry_file)) + amount
        if i == num_siblings:
            i = 0
        elif i == -1:
            i = num_siblings - 1
    except ValueError:
        i = 0

    # make sure the new strings is not unicode
    new_geom = str('%s/%s' % (geometry_dir, siblings[i]))
    sandbox.entity.set_geometry_file(entity, new_geom)
    log.info('Geometry file set to %i of %i in folder %s' % (i + 1, num_siblings, geometry_dir))


def _get_sibling_asset_files(rel_path):
    rel_dir = os.path.dirname(rel_path).lower()
    base_name = os.path.basename(rel_path).lower()
    asset_ext = os.path.splitext(base_name)[1]
    game_folder = _get_game_folder()

    local_siblings = crypy.pakfile.list_local(rel_dir, asset_ext, game_folder)
    is_local = base_name in local_siblings

    pak_siblings = []
    rel_pak_path = sandbox.general.get_pak_from_file(rel_path)
    if rel_pak_path:
        rel_pak_path = rel_pak_path.lower()
        game_folder_base = os.path.basename(game_folder).lower()
        if rel_pak_path.startswith(game_folder_base):
            game_pak_path = os.path.join(os.path.dirname(game_folder), rel_pak_path)
        else:
            game_pak_path = os.path.join(game_folder, rel_pak_path)

        if os.path.exists(game_pak_path):
            pak_siblings = crypy.pakfile.list_pak(rel_dir, asset_ext, game_pak_path, game_folder)

    elif is_local:
        global _OBJ_PAKS_SCANNED
        if not _OBJ_PAKS_SCANNED:
            for pak in [p for p in crypy.pakfile.get_pak_names(game_folder) if p.startswith('objects')]:
                crypy.pakfile.scan_pak(pak, game_folder)
            _OBJ_PAKS_SCANNED = True
        pak_siblings = crypy.pakfile.list_pak(rel_dir, asset_ext, game_folder=game_folder)

    is_in_pak = base_name in pak_siblings

    # remove lod files from the lists
    local_siblings = [f for f in local_siblings if not f.rstrip('.cgf').rstrip(_DIGITS).endswith('_lod')]
    pak_siblings = [f for f in pak_siblings if not f.rstrip('.cgf').rstrip(_DIGITS).endswith('_lod')]

    result_list = sorted(set(pak_siblings).union(local_siblings), key=lambda x: x.lower())
    if result_list:
        log.info('Siblings pak/local: %i%s/%i%s (*found among)'
                 % (len(pak_siblings), '*'[not is_in_pak:],
                    len(local_siblings), '*'[not is_local:]))
        return result_list
    else:
        log.error('Nothing Found for given asset path %s' % rel_path)
        return []


def _get_game_folder():
    global _GAME_FOLDER
    if _GAME_FOLDER is None:
        try:
            _GAME_FOLDER = os.path.normpath(sandbox.general.get_game_folder())
        except Exception:
            import crypy.paths
            _GAME_FOLDER = crypy.paths.get_game_folder().lower()

    return _GAME_FOLDER


def _name_test(entity_name):
    """
    Perform test of the selected object to prevent modification of same-named objects
    """
    sandbox.selection.select_object(entity_name)
    objects = sandbox.selection.get_object_names()
    if len(objects) != 1:
        log.error('Selected entity has NO unique name, please rename object to continue')
        sandbox.selection.clear()
        return False

    layers = sandbox.object.get_object_layer(objects)
    for layer in layers:
        all_objects = sandbox.object.get_all_objects_of_layer(layer)
        if all_objects.count(entity_name) != 1:
            log.error('Selected entity has a sharing name, please rename object to continue')
            return False
    return True


if __name__ == '__main__':
    _main()
