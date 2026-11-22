"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import traceback

from crypy import log
from crypy import process
from crypy.util import xmlib, msgbox
from xml.etree import ElementTree

P4V_NAME = 'Perforce Helix P4V'
P4_EXE = 'p4.exe'
P4V_EXE = 'p4v.exe'
MSG_P4V_RUNNING = ('%s (%s) seems to be running!\nChanges like on '
                   'Diff Associations could be\noverwritten anytime!\n'
                   'So please shut it down to proceed!' % (P4V_NAME, P4V_EXE))
TITLE_P4V_RUNNING = P4V_NAME + ' Running!'
MSG_TOOLS_UPDATED = ("Custom Tools for %s have been changed!\nYou DONT'T "
                     "need to restart. To see the changes:\nJust open up "
                     "the 'Tools' menu once and thats it! Voila!" % P4V_NAME)
P4_SETTINGS_PATH = os.path.join(os.getenv('USERPROFILE'), '.p4qt')
CUSTOMTOOLS_PATH = os.path.join(P4_SETTINGS_PATH, 'customtools.xml')
THIS_DIR = os.path.abspath(os.path.dirname(__file__))
TOOL_TEMPLATE_FILE = os.path.join(THIS_DIR, 'p4v_customtool.template')
FOLDER_TEMPLATE_FILE = os.path.join(THIS_DIR, 'p4v_customfolder.template')
APP_SETTINGS_PATH = os.path.join(P4_SETTINGS_PATH, 'ApplicationSettings.xml')
DEFAULT_DIFF_ARGS = '%1 %2'
CONSOLE_XML = ('<Console>\n'
               '   <CloseOnExit>{}</CloseOnExit>\n'
               '  </Console>\n  ')
PROMPT_XML = ('<Prompt>\n'
              '   <PromptText>{}</PromptText>\n'
              '  </Prompt>\n')
DEFAULT_P4_PATHS = (r'C:\Program Files\Perforce', 'C:\Program Files (x86)\Perforce')
DEFAULT_DIFF_EXE = 'p4merge.exe'


class TAG:
    TOOLDEF = 'CustomToolDef'
    TOOLFOLDER = 'CustomToolFolder'
    TOOLDEF_NAME_PATH = 'Definition/Name'
    ADDTOCONTEXT = 'AddToContext'
    CLOSEONEXIT = 'CloseOnExit'
    INITDIR = 'InitDir'
    REFRESH = 'Refresh'
    ASSOCIATIONS = 'Associations'
    ASSOCIATION = 'Association'
    APPLICATION = 'Application'
    ARGUMENTS = 'Arguments'


def is_running():
    """Check if there is a running p4v process"""
    info = process.get_info_by_name(P4V_EXE, [process.EProcessInfo.ProcessId])
    return info != []


def is_installed():
    """Check if a p4 executable can be found on the system."""
    try:
        return os.path.isfile(get_perforce_path(P4_EXE))
    except RuntimeError:
        return False


class P4CustomTools(object):
    def __init__(self):
        self.customtools_xml = ElementTree.parse(CUSTOMTOOLS_PATH)

    def check(self, name, xml_node):
        """
        Checks the currently installed tools for the named tool.

        :param str name: Identifiable name of the tool to check.
        :param ElementTree.Element xml_node: ElementTree xml node to compare to.
        :return: True if everythings alright! False if needs install or update.
        :rtype: bool
        """
        found_node = self.get_tool_node(name)
        if found_node is None:
            return False

        diff_node = xmlib.get_node_diff_path(xml_node, found_node)
        return diff_node is None

    def get_tool_node(self, name):
        """
        Looks up currently installed tools and returns xml node if found.

        :param str name: Identifiable name of the tool to get the xml node from.
        :param ElementTree.ElementTree customtools_xml: Optional to pass along the
            custom tools element tree if already created.
        :return: ElementTree xml node of named tool or None
        :rtype: ElementTree.Element
        """
        for this_node, this_name in self.iter_tools():
            if this_name == name:
                return this_node

    def iter_tools(self):
        """
        Loops over all the available custom tools found in p4v.

        :param ElementTree.ElementTree customtools_xml: Optional to pass along the
            custom tools element tree if already created.
        :return: ElementTree xml node, node tag name per found tool
        :rtype: ElementTree.Element, str
        """
        for node in self.customtools_xml.findall(TAG.TOOLDEF):
            name_node = node.find(TAG.TOOLDEF_NAME_PATH)
            if name_node is None:
                continue
            yield node, name_node.text

    def add_tool(self, name, xml_node):
        """
        Adds the given xml node to the custom tools if needed.

        :param str name: Identifiable name of the tool to add.
        :param ElementTree.Element xml_node: ElementTree xml node to add.
        :return: True or False if there was something to do.
        :rtype: bool
        """
        found_node = self.get_tool_node(name)
        result = _add_node(self.customtools_xml, found_node, xml_node)
        self.save()
        return result

    def remove_tool(self, name):
        """
        Removes a named tool from the p4v custom tools.

        :param str name: Identifiable name of the tool to remove.
        :return: Result of action: True if found and removed. False: nothing found.
        :rtype: bool
        """
        found_node = self.get_tool_node(name)
        result = _remove_node(self.customtools_xml, found_node)
        self.save()
        return result

    def iter_folders(self):
        """
        Loops over all the available custom tools subfolders found in p4v.

        :param ElementTree.ElementTree customtools_xml: Optional to pass along the
            custom tools element tree if already created.
        :return: ElementTree xml node, node tag name per folder.
        :rtype: ElementTree.Element, str
        """
        for folder_node in self.customtools_xml.findall(TAG.TOOLFOLDER):
            name_node = folder_node.find('Name')
            if name_node is None:
                continue
            yield folder_node, name_node.text

    def get_folder_node(self, name):
        """
        Looks up subfolders among the currently installed custom tools and
        returns xml node if found.

        :param str name: Identifiable name of the subfolder to get the xml node from.
        :param ElementTree.ElementTree customtools_xml: Optional to pass along the
            custom tools element tree if already created.
        :return: ElementTree xml node of named folder or None
        :rtype: ElementTree.Element
        """
        for this_node, this_name in self.iter_folders():
            if this_name == name:
                return this_node

    def check_folder(self, name, folder_node):
        """
        Checks the currently installed tools for the named custom tool folder.

        :param str name: Identifiable name of the folder to check.
        :param ElementTree.Element folder_node: ElementTree xml node to compare to.
        :return: True if everythings alright. False if needs install or update.
        :rtype: bool
        """
        found_node = self.get_folder_node(name)
        if found_node is None:
            return False

        diff_node = xmlib.get_node_diff_path(folder_node, found_node)
        return diff_node is None

    def add_folder(self, name, folder_node):
        """
        Adds the given xml node as a custom tools folder if needed.

        :param str name: Identifiable name of the folder to add.
        :param ElementTree.Element folder_node: ElementTree xml node to add.
        :return: True or False if there was something to do.
        :rtype: bool
        """
        found_node = self.get_folder_node(name)
        result = _add_node(self.customtools_xml, found_node, folder_node)
        self.save()
        return result

    def remove_folder(self, name):
        """
        Removes a named folder from the p4v custom tools.

        :param str name: Identifiable name of the folder to remove.
        :return: Result of action: True if found and removed. False: nothing found.
        :rtype: bool
        """
        found_node = self.get_folder_node(name)
        result = _remove_node(self.customtools_xml, found_node)
        self.save()
        return result

    def save(self):
        self.customtools_xml.write(CUSTOMTOOLS_PATH)

    def notify(self):
        if is_running():
            msgbox.info(MSG_TOOLS_UPDATED, TITLE_P4V_RUNNING)


def create_tool_node(toolname, command, arguments, initdir='',
                     console=False, console_close_on_exit=False,
                     show_prompt=False, prompt_message='',
                     add_to_context_menus=True, refresh=False):
    """
    Creates a p4v custom tool xml node from arguments.

    :param str toolname: Name of the tool like it will appear in p4v menus.
    :param str command: Command string to execute or path of the file to call.
    :param str arguments: Argument replacement string to be passed along with
        the command.
    :param str initdir: Working directory of the command to execute.
    :param bool console: To show an output popup when the tool is executed.
    :param bool console_close_on_exit: Makes the popup disappear as it finishes.
    :param bool show_prompt: To show a text input dialog to the user.
    :param str prompt_message: Text displayed in the input dialog.
    :param bool add_to_context_menus: To show the tool in appcoring right-click
        context menus. False: Only in the Tools menu.
    :rtype: ElementTree.Element
    """
    custom_tool_dict = {
        'toolname': toolname,
        'command': command,
        'arguments': arguments,
        'console': get_console_code(console, console_close_on_exit),
        'prompt': get_prompt_code(show_prompt, prompt_message),
        'context': get_bool_code(add_to_context_menus, TAG.ADDTOCONTEXT),
        'initdir': get_string_code(initdir, TAG.INITDIR),
        'refresh': get_bool_code(refresh, TAG.REFRESH)}

    return create_tool_node_from_dict(custom_tool_dict)


def create_tool_node_from_dict(tool_def_dict):
    """
    Creates a p4v custom tool xml node from a dictionary with according keys.
    Like so::
        def_dic = {
            'toolname': 'Name of the tool like it will appear in p4v menus.'
            'command': 'Command string to execute or path of the file to call.'
            'arguments': 'Argument replacement string passed along with command.'
            'initdir': 'Working directory of the command to execute.'
            'console': True  # To show an output popup when the tool is executed.
            'console_close_on_exit': False  # Makes popup disappear on exit.
        }

    :param dict tool_def_dict: Tool definition dictionary.
    :rtype: ElementTree.Element
    """
    with open(TOOL_TEMPLATE_FILE) as fobj:
        template = fobj.read()

    entry_node = ElementTree.XML(template.format(**tool_def_dict))
    xmlib.indent(entry_node, _level=1)
    return entry_node


def get_console_code(show_console=False, close_on_exit=False):
    """
    Assembles an xml code snippet for the console behaviour configuration.

    :param bool show_console: To have a little console popup when the tool runs.
        True to return the snippet at all! False just gives an empty string.
    :param bool close_on_exit: To have the popup disappear as soon as the
    tool finishes.
    :return: XML code snippet.
    :rtype: str
    """
    if not show_console:
        return ''

    return CONSOLE_XML.format(['false', 'true'][close_on_exit])


def get_prompt_code(show_prompt=False, message=''):
    """
    Assembles an xml code snippet for to display a text input dialog.
    Use $D in the argument string to pass along the result of user input.

    :param bool show_prompt: To have a text input dialog when the tool runs.
        True to return the snippet at all! False just gives an empty string.
    :param str message: To have the message appear above the input field.
    :return: XML code snippet.
    :rtype: str
    """
    if not show_prompt:
        return ''

    return PROMPT_XML.format(message)


def get_bool_code(value, tag_name):
    if not value:
        return ''

    return '<{0}>true</{0}>\n'.format(tag_name)


def get_string_code(value, tag_name):
    if not value:
        return ''

    return '<{0}>{1}</{0}>'.format(tag_name, value)


def create_folder_node(name, add_to_context_menus=True):
    """
    Creates a p4v custom tool folder xml node.

    :param str name: Identifiable display Name of the folder.
    :param bool add_to_context_menus: To add it to according RMB-context menus.
    :rtype: ElementTree.Element
    """
    with open(FOLDER_TEMPLATE_FILE) as fobj:
        template = fobj.read()

    template = template.format(
        name=name,
        context=get_bool_code(add_to_context_menus, TAG.ADDTOCONTEXT))

    folder_node = ElementTree.XML(template)
    xmlib.indent(folder_node, _level=1)
    return folder_node


def append_tooldef(folder_node, tooldef_node):
    def_list = folder_node.find('CustomToolDefList')
    def_list.append(tooldef_node)
    xmlib.indent(folder_node, _level=1)


def _add_node(base_xml, found_node, target_node):
    if found_node is None:
        base_xml.getroot().append(target_node)

    else:
        diff_node = xmlib.get_node_diff_path(target_node, found_node)
        if diff_node is not None:
            # difference found! doing update:
            root = base_xml.getroot()
            root.remove(found_node)
            root.append(target_node)
        else:
            return False

    return True


def _remove_node(base_xml, found_node):
    if found_node is None:
        return False
    else:
        root = base_xml.getroot()
        root.remove(found_node)
        return True


class P4Associations(object):
    def __init__(self):
        self.settings_xml = ElementTree.parse(APP_SETTINGS_PATH)
        self.diff_ass_node = xmlib.get_node(
            self.settings_xml, TAG.ASSOCIATIONS, 'varName', 'Diff' + TAG.ASSOCIATIONS)

    def check(self, ext, app, args=DEFAULT_DIFF_ARGS):
        """
        Checks if a DiffAssociation for given extension and application is set.

        :return: True if the settings are in place already.
        :rtype: bool
        """
        found_app, found_args = self.get(ext)
        if found_app is None:
            return False

        return (os.path.normcase(found_app) == os.path.normcase(app) and
                found_args == args)

    def get_default_diff_app(self):
        if self.diff_ass_node is None:
            return

        run_external = self.diff_ass_node.find('RunExternal')
        if run_external is not None and run_external.text == 'false':
            return get_perforce_path(DEFAULT_DIFF_EXE)

        app_node = self.diff_ass_node.find(TAG.ASSOCIATION + '/' + TAG.APPLICATION)
        if app_node is None:
            return get_perforce_path(DEFAULT_DIFF_EXE)

        if os.path.isfile(app_node.text):
            return app_node.text
        else:
            return get_perforce_path(DEFAULT_DIFF_EXE)

    def get(self, ext):
        """
        Looks up the currently set Association for given ext.

        :return: Tuple of 2 strings: application path, arguments. None, None
            if no such association was found.
        :rtype: tuple[str, str]
        """
        if self.diff_ass_node is None:
            return None, None

        prop_list = xmlib.get_node(
            self.diff_ass_node, 'PropertyList', 'varName', TAG.ASSOCIATIONS)
        if prop_list is None:
            return None, None

        ext = _fix_ext(ext)
        try:
            for ass_node in prop_list.iter(TAG.ASSOCIATION):
                if ass_node.get('varName').lower() == ext:
                    app_node = ass_node.find(TAG.APPLICATION)
                    arg_node = ass_node.find(TAG.ARGUMENTS)
                    return app_node.text, arg_node.text

        except Exception:
            log.error(traceback.format_exc().strip())
            pass

        return None, None

    def set(self, ext, app, args=DEFAULT_DIFF_ARGS):
        if self.still_running():
            return

        if self.diff_ass_node is None:
            self.diff_ass_node = ElementTree.Element(
                TAG.ASSOCIATIONS, {'varName': 'Diff' + TAG.ASSOCIATIONS})
            self.settings_xml.getroot().append(self.diff_ass_node)

        changed = False
        prop_list = xmlib.get_node(
            self.diff_ass_node, 'PropertyList', 'varName', TAG.ASSOCIATIONS)
        if prop_list is None:
            prop_list = ElementTree.Element(
                'PropertyList', {'varName': TAG.ASSOCIATIONS})
            self.diff_ass_node.append(prop_list)

        ext = _fix_ext(ext)
        ass_node = None
        for this_node in prop_list.iter(TAG.ASSOCIATION):
            if this_node.get('varName').lower() == ext:
                ass_node = this_node
                break
        if ass_node is None:
            ass_node = ElementTree.Element(
                TAG.ASSOCIATION, {'varName': ext})
            prop_list.append(ass_node)

        app = app.replace('\\', '/')
        for tag, text in ((TAG.APPLICATION, app), (TAG.ARGUMENTS, args)):
            node = ass_node.find(tag)
            if node is None:
                node = ElementTree.Element(tag)
                ass_node.append(node)

            if node.text != text:
                changed = True
                node.text = text
        if not changed:
            log.info('There was nothing changed setting "%s" to "%s %s"' %
                     (ext, app, args))
        self.save()

    def still_running(self):
        canceled = False
        while is_running() and not canceled:
            log.debug('p4v is_running ...')
            canceled = msgbox.canceled(MSG_P4V_RUNNING, TITLE_P4V_RUNNING)
        if canceled:
            return True
        else:
            return False

    def remove(self, ext):
        if self.still_running():
            return False

        if self.diff_ass_node is None:
            return True

        prop_list = xmlib.get_node(
            self.diff_ass_node, 'PropertyList', 'varName', TAG.ASSOCIATIONS)
        if prop_list is None:
            return True

        ext = _fix_ext(ext)
        for this_node in prop_list.iter(TAG.ASSOCIATION):
            if this_node.get('varName').lower() == ext:
                prop_list.remove(this_node)
                break
        self.save()
        return True

    def save(self):
        self.settings_xml.write(APP_SETTINGS_PATH)


def get_perforce_path(*subpath):
    """
    Try to retrieve the path where Perforce is installed.

    Note that a default installation does not put that location into the registry!
    :param str subpath: If given builds the path with the subpath joined together.
    :rtype: str
    """
    perforce_path = ''
    for path in DEFAULT_P4_PATHS:
        if os.path.isdir(path):
            perforce_path = path
            break

    if not perforce_path:
        for path in os.environ['PATH'].split(';'):
            path = path.strip()
            if not path:
                continue
            if os.path.isfile(os.path.join(path, P4_EXE)):
                perforce_path = path
                break

    if not perforce_path:
        raise RuntimeError('Could not retrieve a valid Perfoce installation path!')
    if not subpath:
        return perforce_path
    return os.path.join(perforce_path, *subpath)


def get_diff_app():
    """
    Shortcut to get the code-diff app set in Perforce View.

    Or if unavailable: A diff app set by the crypy.user_apps.choice module.
    :return: String path to an existing executable.
    :rtype: str
    """
    # first try the p4v default diff app
    p4assos = P4Associations()
    diff_app = p4assos.get_default_diff_app()
    # then try user_apps.choice
    if diff_app is None or diff_app.strip() == '':
        import crypy.user_apps.choice
        user_choice_diff_app = crypy.user_apps.choice.get('diff')
        if user_choice_diff_app:
            diff_app = user_choice_diff_app

    if diff_app and os.path.isfile(diff_app):
        return diff_app


def _fix_ext(ext):
    ext = ext.lower()
    if ext.startswith('.'):
        ext = ext[1:]
    return ext


def _test_custom_tools():
    p4cts = P4CustomTools()
    for node, name in p4cts.iter_tools():
        print('node: %s %s' % (name, node))
    for folder_node, name in p4cts.iter_folders():
        print('folder: %s %s' % (name, folder_node))

    TEST_TOOL_NAME = 'P4VCustomtoolTest'
    node = create_tool_node(
        toolname=TEST_TOOL_NAME,
        command=os.path.join(THIS_DIR, TEST_TOOL_NAME + '.exe'),
        arguments='$c %D',
        initdir=THIS_DIR,
        console=True,
        console_close_on_exit=False,
        add_to_context_menus=True)

    did_something = p4cts.add_tool(TEST_TOOL_NAME, node)
    print('did_something: %s' % did_something)
    needs_update = not p4cts.check(TEST_TOOL_NAME, node)
    print('needs_update: %s' % needs_update)
    p4cts.remove_tool(TEST_TOOL_NAME)
    removed = not p4cts.check(TEST_TOOL_NAME, node)
    print('removed: %s' % removed)


def _test_associations():
    p4ass = P4Associations()
    app, _arg = p4ass.get('xml')
    print('app: %s' % app)

    if not is_running():
        app = 'C:/techart/st_main/perforce/CryXmlDiff/CryXmlDiff.exe'
        if not p4ass.check('xml', app):
            p4ass.set('xml', app)
        else:
            print('already set!')
        checkd = p4ass.check('xml', app)
        assert(checkd)
        print('checkd: %s' % checkd)

        p4ass.remove('xml')

        checkd = p4ass.check('xml', app)
        assert(checkd is False)
        print('checkd: %s' % checkd)
    else:
        print('cannot test further %s running!' % P4V_EXE)

    diff_app = p4ass.get_default_diff_app()
    print('diff_app: %s' % diff_app)


if __name__ == '__main__':
    _test_custom_tools()
    _test_associations()
    p4path = get_perforce_path()
    print('p4path: %s' % p4path)
