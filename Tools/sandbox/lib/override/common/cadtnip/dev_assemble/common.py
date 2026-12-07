"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from crypy import log


def _post_assemble():
    print(('=' * 40) + '\n'
          'Assembling finished! But you need to restart Sandbox!\n '
          'There is currently no way of rebuilding the menus on the fly :(\n'
          + ('=' * 40))
