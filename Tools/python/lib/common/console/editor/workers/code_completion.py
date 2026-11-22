import jedi.api.helpers

from pyqode.python.backend.workers import icon_from_typename
# import re
# import ast


class CustomJediCompletionProvider(object):
    """
    Provides code completion using the awesome `jedi`_  library

    .. _`jedi`: https://github.com/davidhalter/jedi
    """

    @staticmethod
    def complete(code, line, column, path, encoding, _prefix):
        """
        Complete python code using `jedi`_.

        :returns: A list of completions.
        """

        ret_val = []
        try:
            script = jedi.Script(code, line + 1, column, path, encoding)
            completions = script.completions()

            interpreter = jedi.Interpreter(code, [globals().copy()])
            name = jedi.api.helpers.get_on_completion_name(
                interpreter._get_module(), code.splitlines(), (line + 1, column))

            before = code[:len(code) - len(name)]
            completions.extend(
                [before + c.name_with_symbols for c in interpreter.completions()])

        # Straight Exception because `jedi.NotFoundError` is no more.
        except Exception:
            completions = []
            pass

        if path:
            ret_val.append(path)

        for completion in completions:
            ret_val.append({
                'name': completion.name,
                'icon': icon_from_typename(completion.name, completion.type),
                'tooltip': completion.description})

        return ret_val


def _test0():
    """Test the default jedi example"""
    source = '\nimport json\njson.lo'
    script = jedi.Script(source, 3, len('json.lo'), 'example.py')
    print('script: %s' % script)
    print('completions: %s' % script.completions())


def _test():
    """Test example like with data that could come from an editor"""
    p = CustomJediCompletionProvider()
    data = {'code': u'import os\nimport crypy.p4\nimport crypy.file\nimport crypy.paths\nimport crypy.environment\nimport crypy.util.str\nreload(crypy.p4)\nimport uuid\ni\np = r\'C:\\techart\\st_main\\python\\lib\\common\\crypy\\test\\res\'\np2 = r\'C:\\techart\\st_main\\python\\lib\\common\\crypy\\test\\res\\sdjf\\test_p4.txt\'\nos.getenv("CRYTOOLSPATH")\n\nos.getcwd()\nos.chdir(p)\nTEST_FILE1 = \'test_p4.txt\'\nos.path.isfile(TEST_FILE1)\np4 = crypy.p4.connect()\ncrypy.p4.get_valid_workspace(TEST_FILE1)\np4.user\nstats2 = crypy.p4.fstat(TEST_FILE1, p4)[0]\nos.remove(stats[\'clientFile\'])\ncrypy.file.write_enable(stats[\'clientFile\'])\ncrypy.file.is_write_enabled(stats[\'clientFile\'])\ncrypy.p4.checkout(stats[\'depotFile\'], p4=p4)\ncrypy.p4.sync(stats[\'depotFile\'], p4=p4)\ncrypy.p4.sync(stats[\'depotFile\'], p4=p4, force=True)\ncrypy.p4.revert(stats[\'depotFile\'], p4=p4)\ncrypy.p4.remove_from_workspace(stats[\'depotFile\'], p4=p4)\ncrypy.p4.download_file(stats[\'depotFile\'], p2, p4=p4)\n\n\nc = p4.run_describe(1994652)[0]\nimport time\ncrypy.util.str.human_time(time.time() - int(c[\'time\']), 2)\n\ndfs = set([\'//support_tools/st_main/python/lib/common/crypy/ui/multitoolwindow.py\', \'//support_tools/st_main/python/lib/common/crypy/util/xml_diff.py\', \'//support_tools/st_main/python/lib/common/crypy/ui/toolwindow_dev.py\', \'//support_tools/st_main/python/lib/common/crypy/ui/uifilereader.py\', \'//support_tools/st_main/python/lib/common/crypy/export/ui.py\', \'//support_tools/st_main/python/lib/common/crypy/ui/native/__init__.py\', \'//support_tools/st_main/python/lib/common/crypy/pakfile.py\', \'//support_tools/st_main/python/lib/common/crypy/config.py\', \'//support_tools/st_main/python/lib/common/crypy/common/error_catch.py\', \'//support_tools/st_main/python/lib/common/crypy/ui/widgets/__init__.py\', \'//support_tools/st_main/python/lib/common/crypy/xmlib.py\', \'//support_tools/st_main/python/lib/common/crypy/pytek.py\', \'//support_tools/st_main/python/lib/common/crypy/user_apps/finders/__init__.py\', \'//support_tools/st_main/python/lib/common/crypy/settings/_settings_common.py\', \'//support_tools/st_main/python/lib/common/crypy/user_apps/user_app.py\', \'//support_tools/st_main/python/lib/common/crypy/_cadt/cadt_assemble.py\', \'//support_tools/st_main/python/lib/common/crypy/settings/settings_common.py\'])\n\nfor c in crypy.p4.get_changelist_numbers(p4, p4.client):\n    this_files = crypy.p4.get_changelist_files(c, p4, p4.client)\n    intsec = dfs.intersection(this_files)\n    if intsec:\n        desc = p4.run_describe(c)[0]\n        print(\'%s:\\n\' % c)\n        print(desc[\'desc\'])\n        print(intsec)\n\nc1 = {\'x\': 123412, \'y\': 743534}\nc2 = {\'g\': 123, \'h\': 34545}\nx = set(c1) + set(c2)\nx.update(c2)\n\n\n2**8 / 2\n\n\ncrypy.environment.host_type()\ncrypy.environment.host_name()\ncrypy.environment.is_standalone()\n',
            'encoding': u'UTF-8',
            'column': 0,
            'prefix': u'i',
            'request_id': 1,
            'path': u'C:\\Users\\eric\\AppData\\Local\\Crytek\\PyConsole\\9f3341d3710b74c1bace9f7d9d287f157faea4f4\\5e13492b-cbc0-423d-be7e-9a346f6cf2c3.py',
            'line': 8
            }
    code = data['code']
    line = data['line']
    column = data['column']
    path = data['path']
    encoding = data['encoding']
    prefix = data['prefix']
    _req_id = data['request_id']
    res = p.complete(code, line, column, path, encoding, prefix)
    print('res: %s' % res)


if __name__ == '__main__':
    _test0()
    _test()
