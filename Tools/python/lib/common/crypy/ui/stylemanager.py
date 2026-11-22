"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import json
from CrySide import QtGui
import crypy.path_iter
from crypy.common import Singleton


_css_ext = ".qss"
_sass_ext = ".qscss"
_style_ext = ".tws"
_compiled_sass_prefix = '_compiled_sass_'


class OutputStyle:
    nested = 'nested'
    compact = 'compact'
    expanded = 'expanded'
    compressed = 'compressed'


class ToolWindowStyle(object):

    def __init__(self, theme_file_path):
        """
        :param theme_file_path: Path to the .tws theme file.
        :type theme_file_path: str
        """
        if not os.path.isfile(theme_file_path):
            raise IOError("Style cannot be created, file " + theme_file_path + " does not exist.")

        with open(theme_file_path) as json_file:
            theme_json = json.load(json_file)

        self._dir = os.path.split(theme_file_path)[0]
        self._name = theme_json["name"]
        self._css_rel_path = theme_json["stylesheet"]
        self._css_path = os.path.join(self._dir, self._css_rel_path)
        # target might be relative to theme_file_path!
        self._css_dir, self._css_basename = os.path.split(self._css_path)
        self._css_ext = os.path.splitext(self._css_basename)[1]
        self._compiled_path = os.path.join(self._css_dir, _compiled_sass_prefix + self._css_basename)
        self._css = ''

        icon_tints = theme_json.get("icons_tints", {})

        self._icon_tint_normal = QtGui.QColor(icon_tints.get("normal", None))
        self._icon_tint_disabled = QtGui.QColor(icon_tints.get("disabled", None))
        self._icon_tint_active = QtGui.QColor(icon_tints.get("active", None))
        self._icon_tint_selected = QtGui.QColor(icon_tints.get("selected", None))

        alert_colors = theme_json.get("alert_colors", {})

        self._alert_color_neutral = QtGui.QColor(alert_colors.get("neutral", "#FFFFFF"))
        self._alert_color_warning = QtGui.QColor(alert_colors.get("warning", "#FFFF00"))
        self._alert_color_error = QtGui.QColor(alert_colors.get("error", "#FF0000"))
        self._alert_color_success = QtGui.QColor(alert_colors.get("success", "#00FF00"))

        self._loaded = False

    @property
    def directory(self):
        """
        :return: Directory of the style.
        :rtype: str
        """
        return self._dir

    @property
    def name(self):
        """
        :return: Name of the style.
        :rtype: str
        """
        return self._name

    @property
    def stylesheet(self):
        """
        :return: The contents of the style's stylesheet. In css format, ready to be fed to a QtGui.QWidget or QtGui.QApplication.
        :rtype: str
        """
        if not self._loaded:
            self._load()
        return self._css

    @property
    def stylesheet_path(self):
        """
        :return: The path to the style's stylesheet.
        :rtype: str
        """
        return self._css_path

    @property
    def alert_color_neutral(self):
        """
        :return: The neutral alert color.
        :rtype: QtGui.QColor
        """
        return self._alert_color_neutral

    @property
    def alert_color_warning(self):
        """
        :return: The warning alert color.
        :rtype: QtGui.QColor
        """
        return self._alert_color_warning

    @property
    def alert_color_error(self):
        """
        :return: The error alert color.
        :rtype: QtGui.QColor
        """
        return self._alert_color_error

    @property
    def alert_color_success(self):
        """
        :return: The sucess alert color.
        :rtype: QtGui.QColor
        """
        return self._alert_color_success

    @property
    def icon_tint_normal(self):
        """
        :return: The normal icon color.
        :rtype: QtGui.QColor
        """
        return self._icon_tint_normal

    @property
    def icon_tint_disabled(self):
        """
        :return: The disabled icon color.
        :rtype: QtGui.QColor
        """
        return self._icon_tint_disabled

    @property
    def icon_tint_active(self):
        """
        :return: The active icon color.
        :rtype: QtGui.QColor
        """
        return self._icon_tint_active

    @property
    def icon_tint_selected(self):
        """
        :return: The selected icon color.
        :rtype: QtGui.QColor
        """
        return self._icon_tint_selected

    def reload(self):
        """
        Reload the style from disk.
        """
        self._unload()

        # forces re-compile if original css is actually there!
        if os.path.isfile(self._css_path):
            import crypy.file
            crypy.file.delete(self._compiled_path, silent=True)

        self._load()

    def _load(self):
        from crypy.ui.cryicon import CryIcon
        if self._icon_tint_normal:
            CryIcon.SetDefaultTint(QtGui.QIcon.Normal, self._icon_tint_normal)
        if self._icon_tint_disabled:
            CryIcon.SetDefaultTint(QtGui.QIcon.Disabled, self._icon_tint_disabled)
        if self._icon_tint_active:
            CryIcon.SetDefaultTint(QtGui.QIcon.Active, self._icon_tint_active)
        if self._icon_tint_selected:
            CryIcon.SetDefaultTint(QtGui.QIcon.Selected, self._icon_tint_selected)

        if self._css_ext == _sass_ext:
            compiled_exists = os.path.isfile(self._compiled_path)
            source_exists = os.path.isfile(self._css_path)
            if not compiled_exists or source_exists and (
                    os.path.getmtime(self._css_path) >
                    os.path.getmtime(self._compiled_path)):
                # compiled is missing or older
                self._css = compile_sass(self._css_path, self._compiled_path)

            elif not compiled_exists and not source_exists:
                raise RuntimeError(
                    'Cannot load style "%s"! Neither source nor compiled css '
                    'files available!' % self._name)
            else:
                with open(self._compiled_path) as css_file:
                    self._css = css_file.read()

        else:
            with open(self._css_path, 'r') as css_file:
                self._css = css_file.read().replace('\n', '')

        self._loaded = True

    def _unload(self):
        if not self._loaded:
            return

        self._loaded = False


class StyleManager(Singleton):

    def __init__(self):
        """
        The StyleManager is responsible for keeping track of all available styles, loading, and applying them. Styles
        are searched for in the crypy/ui/styles directory, and are json formatted ".tws" files.
        """
        super(StyleManager, self).__init__()
        self.style_folder = os.path.join(os.path.dirname(os.path.realpath(__file__)), "styles")

        self._known_styles = {}
        self._active_style = None
        self.build_style_list()
        self.switch_style(self.default_style_name)

    @property
    def default_style_name(self):
        """
        Read-only property that returns the name of the default style.

        :return: The name of the default style.
        :rtype: str
        """
        return "Sandbox"

    @property
    def known_styles(self):
        """
        Read-only property that returns a dictionary of all the currently known styles. These styles may or may not
        be currently loaded.

        :return: A dictionary of known styles.
        :rtype: collections.OrderedDict
        """
        return self._known_styles

    @property
    def active_style(self):
        """
        Read-only property that returns the currently active style.

        :return: The currently active style
        :rtype: ToolWindowStyle
        """
        return self._active_style

    def build_style_list(self):
        """
        Scans the style directory, and updates the known_styles dictionary with the styles it finds.
        """
        self.known_styles.clear()
        self.known_styles["None"] = None

        for folder_item in crypy.path_iter.dirs(self.style_folder):
            for item in crypy.path_iter.ext(folder_item.path, _style_ext):
                try:
                    found_style = ToolWindowStyle(item.path)
                    self.known_styles[found_style.name] = found_style
                except ValueError as error:
                    print('Error getting ToolWindowStyle '
                          '"%s" from dir "%s":\n%s' %
                          (item.base, folder_item.path, error))

    def switch_style(self, style_name):
        """
        :param style_name: Name of the style
        :type style_name: str

        Switch the environment's style to the style with the specified name.
        """
        style = self.known_styles.get(style_name, None)
        self._active_style = style
        from crypy.ui.toolmanager import ToolManager
        if style is not None:
            ToolManager().set_style_sheet(style.stylesheet)
        else:
            ToolManager().set_style_sheet("")

    def reload_current_style(self):
        """
        Reload and reapply the currently active style from disk.
        """
        if self._active_style:
            self._active_style.reload()
            self.switch_style(self._active_style.name)


def compile_sass(source_file_path, target_file_path, output_style=None):
    import qtsass
    if output_style is None:
        output_style = OutputStyle.compressed

    css_code = qtsass.compile_filename(source_file_path, target_file_path,
                                       output_style=output_style)
    return css_code


def _test_compile():
    # testing the compile function
    import uuid
    import sass
    # some qss code
    source_code = (
        '$checkbox_size: 10px;\n\n'
        'QCheckBox {\n'
        '    height: $checkbox_size;\n}\n'
        'QPushButton {\n'
        '    background: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 1,\n'
        '        stop: 0.1 blue, stop: 0.8 green,'
        '        stop: 1.0 rgba(255, 10, 10, 85%));}\n'
    )

    name = str(uuid.uuid4())
    # extension is important!
    source_file = os.path.abspath(name + _sass_ext)
    target_file = os.path.abspath(name + _compiled_sass_prefix + _css_ext)
    print('source_code:>\n%s\n<' % source_code)

    with open(source_file, 'w') as fobj:
        fobj.write(source_code)
    assert(os.path.isfile(source_file))

    try:
        assert(not os.path.isfile(target_file))
        css_code = compile_sass(source_file, target_file, OutputStyle.compressed)
        assert(os.path.isfile(target_file))
        os.unlink(target_file)
        print('css_code:>\n%s\n<' % css_code)
    except sass.CompileError as error:
        print('error: %s' % error)
    os.unlink(source_file)


if __name__ == '__main__':
    _test_compile()
