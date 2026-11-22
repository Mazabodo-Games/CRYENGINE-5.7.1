"""
Shim module to monkeypatch pyside2uic to generate CrySide compatible code
"""
import sys
from pyside2uic import __version__, _display_code
from pyside2uic.Compiler import indenter, compiler, qtproxies
from pyside2uic.Compiler.qtproxies import as_string
from pyside2uic import driver

_header = """# -*- coding: utf-8 -*-

# Form implementation generated from reading ui file '%s'
#
# Created: %s
#      by: cryside-uic %s running on CrySide %s
#
# WARNING! All changes made in this file will be lost!

"""


def _create_top_level_widget(self, classname, widgetname):
    _intender = compiler.getIndenter()
    _intender.level = 0

    _intender.write("from CrySide import QtCore, QtGui, QtWidgets")
    _intender.write("")

    _intender.write("class Ui_%s(object):" % self.uiname)
    _intender.indent()
    _intender.write("def setupUi(self, %s):" % widgetname)
    _intender.indent()
    w = self.factory.createQObject(classname, widgetname, (),
                                   is_attribute=False,
                                   no_instantiation=True)
    w.baseclass = classname
    w.uiclass = "Ui_%s" % self.uiname
    return w

compiler.UICompiler.createToplevelWidget = _create_top_level_widget


def _preview(self):
    """ Preview the .ui file.  Return the exit status to be passed back to
    the parent process.
    """

    from CrySide import QtUiTools
    from CrySide import QtGui
    from CrySide import QtWidgets

    app = QtWidgets.QApplication([self._ui_file])
    widget = QtUiTools.QUiLoader().load(self._ui_file)
    widget.show()

    return app.exec_()

driver.Driver._preview = _preview


def _no_translate(self):
    return as_string(self.string, encode=False)

qtproxies.i18n_string.__str__ = _no_translate


def _crysidecompile_ui(uifile, pyfile, execute=False, indent=4, from_imports=False):
    from time import ctime
    import CrySide

    try:
        uifname = uifile.name
    except AttributeError:
        uifname = uifile

    indenter.indentwidth = indent

    global CrySideToolsVersion
    pyfile.write(_header % (uifname, ctime(), __version__, CrySide.__version__))

    winfo = compiler.UICompiler().compileUi(uifile, pyfile, from_imports)

    if execute:
        indenter.write_code(_display_code % winfo)

sys.modules["pyside2uic"].__dict__["compileUi"] = _crysidecompile_ui

# now import whole pyside2uic, so crysideuic has the same api
from pyside2uic import *
from pyside2uic.objcreator import widgetPluginPath
