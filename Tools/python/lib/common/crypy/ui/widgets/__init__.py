"""
This package provides a number of useful complex widgets.

There is no broad import anymore. Please import the desired modules directly::

    from crypy.ui.widgets import flow_layout
    ...

        layout = flow_layout.FlowLayout(self)

    And have a look at the comprehensive demo zoo in:
        /standalone/Examples/widgets

Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""


if __name__ == '__main__':
    from crypy.util import five
    import crypy.ui.util

    modules = {}
    for class_type, classes in five.iteritems(crypy.ui.util.get_cryui_classes()):
        for name, widget_cls in five.iteritems(classes):
            modules.setdefault(widget_cls.__module__, []).append(name)
    for module, names in sorted(modules.iteritems(), key=lambda k: k[0].lower()):
        print('%s\n  %s\n' % (module, '\n  '.join(names)))
    print('Thats %i widgets and dialogs available from %i modules!' %
          (sum([len(ws) for ws in modules.itervalues()]), len(modules)))
