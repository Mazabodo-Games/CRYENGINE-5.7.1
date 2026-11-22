"""
Dev helper to unify and reduce these redundant and ugly __name__main__ code
snippets in our widget library.

Example::

    # pylint: disable=ungrouped-imports
    from crypy.ui.widgets import _example_runner
    _example_runner.run_widgets()

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import imp
import crypy.paths
import crypy.path_iter
import crypy.util.str
from crypy import log

DEFAULT_EXAMPLE_SUFFIX = '_example'
DEFAULT_EXAMPLE_DIR = ('Examples', 'widgets')


def run_widgets(name=None):
    """
    Fetch and run according example module file from the default repository.

    :param str name: Provide a name if the target example module name does not exist or
        is retrievable from the calling module name.
    """
    module = _get_caller()
    source_filename = os.path.basename(module.__file__)
    if name is None:
        name, _ = os.path.splitext(source_filename)

    widgets_path = crypy.paths.get_python_apps(*DEFAULT_EXAMPLE_DIR)
    examples_names = [item.base for item in crypy.path_iter.ext(widgets_path, 'py')
                      if not item.base.startswith('_')]

    if name in examples_names:
        run(widgets_path, name)
        return

    try_name = crypy.util.str.ensure_suffix(name, DEFAULT_EXAMPLE_SUFFIX)
    if try_name in examples_names:
        run(widgets_path, try_name)
        return

    log.error(
        'Could not find widget example module for "%s"\n'
        'Available example modules are:\n  %s' % (name, '\n  '.join(examples_names)))

    from crypy.util import msgbox
    if msgbox.accepted(
            'There seems to be no widget example module for this file!\n'
            'Do you want me to create such a module for you?\n\n  "%s"' % try_name,
            'Create Widget Example?'):
        create_new_widget_example(try_name, module)
        run_widgets(name)
    else:
        raise RuntimeError(
            'No widget example module found for "%s"!\n  Look into log for '
            'available names.' % name)


def run(path, name):
    """
    Run first Toolwindow class found with given path and module name.
    """
    file_obj, file_path, desc = imp.find_module(name, [path])
    module = imp.load_module(name, file_obj, file_path, desc)
    file_obj.close()

    if hasattr(module, 'show'):
        module.show()
        return

    if hasattr(module, 'Example'):
        module.Example.run_standalone()
        return

    import inspect
    for name, member in inspect.getmembers(module, inspect.isclass):
        if issubclass(member, crypy.ui.ToolWindow):
            member.run_standalone()
            return

    raise RuntimeError(
        'Unable to run example from module "%s"!\n'
        'No "show" function, no "Example" or "Toolwindow" class ...' % (module))


def create_new_widget_example(name, source_module):
    widgets_path = crypy.paths.get_python_apps(*DEFAULT_EXAMPLE_DIR)
    example_template_path = os.path.join(widgets_path, DEFAULT_EXAMPLE_SUFFIX + '.py')
    if not os.path.isfile(example_template_path):
        raise RuntimeError('Unable to create widget example without example template!')

    source_filename = os.path.basename(source_module.__file__)
    source_basename, _ = os.path.splitext(source_filename)

    with open(example_template_path) as file_obj:
        lines = file_obj.read().split('\n')

    import inspect
    from CrySide import QtWidgets
    classes = [c for n, c in inspect.getmembers(source_module, inspect.isclass)
               if issubclass(c, QtWidgets.QWidget)]
    class_name = classes[0].__name__ if classes else 'ClassName'

    # make some amendments ...
    if lines[1] == 'An Example tool to make examples from.':
        lines[1] = 'An Example for the %s library widget module.' % source_basename
    if lines[7] == '# use from crypy.ui.widgets import widget_module':
        lines[7] = 'from crypy.ui.widgets import ' + source_basename
    if lines[19] == '':
        indent = '        # '
        # lines[19] = (
        #     '        # put you code here like:\n'

        #     '        # self.main_layout.addWidget(widget)\n\n')
        lines.insert(19, indent + 'put you code here like:')
        lines.insert(20, indent + 'widget = %s.%s(self)' % (source_basename, class_name))
        lines.insert(21, indent + 'self.main_layout.addWidget(widget)')
        lines.insert(22, '')

    target_example_path = os.path.join(widgets_path, name + '.py')
    with open(target_example_path, 'w') as file_obj:
        file_obj.write('\n'.join(lines))


def _get_caller():
    import sys
    import inspect
    # pylint: disable=protected-access
    obj = sys._getframe(2)
    caller_module = inspect.getmodule(obj)
    return caller_module


if __name__ == "__main__":
    pass
