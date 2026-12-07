"""
Crytek python scripting utilities

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import types
import traceback

import crypy.environment
from crypy import log
from crypy.util.five import STRING_TYPES


def reload_(objects, verbose=False, *_args):
    """
    error catching module reload
    because some reloads lack the traceback and don't say whats wrong
    """
    if not isinstance(objects, list):
        objects = [objects]
    for obj in objects:
        # given a string try to get the module via name from sys.module dict
        if isinstance(obj, STRING_TYPES):
            if obj in sys.modules:
                obj = sys.modules[obj]
            else:
                if verbose:
                    log.error('%s not found in sys.modules!' % obj)
                continue

        if not _is_module(obj):
            log.error('Not a module: %s' % obj)
            continue
        if obj.__name__ == '__main__':
            log.debug('Not reloading __main__ ...')
            continue

        try:
            reload(obj)
            if verbose:
                log.info('module reloaded: %s - %s' % (obj.__name__, obj))
        except Exception as error:
            log.error(error)
            error = traceback.format_exc().strip()
            log.info('Error while reloading module: %s' % obj.__name__)
            log.error(error)
            continue


def handle_error(err, func, localDict, mod=None):
    """
    Cares for error report creation and either just displays or actually sends the report to devs.
    """
    from pprint import pprint
    if 'err' in localDict:
        localDict.pop('err')
    report = create_error_report(err, func, mod, localDict)
    # Do not send a mail if the current username is in the authors
    if not crypy.environment.is_release():
        log.info('ERROR catched! here is the report:')
        pprint(report)
        log.info('and the traceback:\n%s' % report['error']['traceback'])
        msg = 'ERROR catched: "%s" - report NOT sent because dev' % str(report['error']['message'])
    else:
        send_error_report(report)
        msg = 'ERROR catched: "%s" - report sent to authors (%s)' % (str(report['error']['message']), ', '.join(report['script']['author']))
    log.error(msg)


def create_error_report(error, func=None, mod=None, localDict=None):
    '''
    Used in addition to an exception or error
    creates a structured report dict with the following:

    error:
        message, type, traceback, operation name
    script:
        module, path, author, version, datafound
    environment:
        user name, machine name, time
    maya:
        scene name, selection, version
    python:
        version, executable
    '''
    import inspect
    from datetime import datetime

    errorNfo = {'error': {}, 'script': {}, 'user': {}, 'python': {}}
    # error nfo
    errorNfo['error']['traceback'] = traceback.format_exc().strip()
    errorNfo['error']['message'] = str(error).strip()
    errorNfo['error']['type'] = '"' + str(type(error)) + '" - "' + str(error.__class__) + '" - "' + str(error.__doc__) + '"'
    errorNfo['error']['funcParams'] = get_params(sys.exc_info()[2])

    # script nfo
    if inspect.isfunction(func) or inspect.ismethod(func):
        errorNfo['script']['function'] = func.__name__
        if mod is not None:
            mod = inspect.getmodule(func)
            errorNfo['script']['module'] = mod.__name__
            errorNfo['script']['path'] = mod.__file__
        author_info = get_author_info(func)
        for attr, value in author_info.items():
            # make sure authors is always a list
            if attr == 'author':
                if isinstance(value, STRING_TYPES):
                    value = [a.strip() for a in value.split(',') if a.strip()]
                elif isinstance(value, tuple):
                    value = list(value)
            errorNfo['script'][attr] = value
    # to list these reports one can put it in string names
    elif isinstance(func, STRING_TYPES):
        errorNfo['script']['function'] = func
    elif hasattr(func, 'name'):
        errorNfo['script']['function'] = func.name
    else:
        errorNfo['script']['function'] = str(func)

    # no author found? make it the 'tabot'
    if 'author' not in errorNfo['script']:
        errorNfo['script']['author'] = ['tabot']

    # user nfo
    errorNfo['user']['time'] = str(datetime.now())
    errorNfo['user']['machine'] = os.environ['COMPUTERNAME']
    errorNfo['user']['name'] = os.environ['USERNAME']

    # python nfo
    errorNfo['python']['executable'] = sys.executable
    errorNfo['python']['version'] = sys.version
    errorNfo['python']['locals'] = localDict

    # maya nfo
    if os.path.basename(errorNfo['python']['executable']) in ['maya.exe', 'mayapy.exe']:
        import importlib
        errorNfo['maya'] = {}
        if 'maya' not in sys.modules:
            maya_standalone = importlib.import_module('maya.standalone')
            maya_standalone.initialize(name='python')
        maya_cmds = importlib.import_module('maya.cmds')
        errorNfo['maya']['version'] = maya_cmds.about(version=1)
        errorNfo['maya']['sceneName'] = maya_cmds.file(q=True, sn=True)
        # don't store more than first 10 objs if there are any at all
        sel = maya_cmds.ls(sl=True)
        errorNfo['maya']['selection'] = {'count': len(sel), 'objects': sel[0:9]}
    return errorNfo


def send_error_report(report):
    '''
    Assembles email out of report dictionary pytek.create_error_report yields

    :param report: feed it the output of create_error_report
    :type report: dict
    '''
    import crypy.mail

    # get author from report
    author = report['script']['author']
    # assemble heading of the mail
    body = '<h1>Hi ' + ', '.join(author).title() + '!</h1>'
    filenm = os.path.basename(report['script'].get('path', ''))
    subj = '[ERROR] ' + filenm + ' - ' + report['script']['function'] + ' "' + report['error']['message'] + '"'
    body += 'I\'m sorry to tell you but... The module: <b>"' + filenm + '"</b> just threw an error!<br>Here is what I got:<br><br>'
    # arrange the body details with a useful order
    for section in 'error', 'script', 'user', 'maya', 'python':
        body += '<b><font size=4>' + section + ':</font></b><br>'
        for item in report[section]:
            body += '<b><font size=2>' + item + ':  </font></b><br>'
            body += '<div style="margin-left: 15px;">'
            if isinstance(report[section][item], dict):
                for key in report[section][item]:
                    body += key + ': "' + str(report[section][item][key]) + '"<br>'
            else:
                body += str(report[section][item])
            body += '</div>'
        body += '<br>'
    # and away with it!
    crypy.mail.send(subj, body, author)


def get_params(tb):
    '''
    from a recent traceback this gets the values that were passed to a function

    @author: chrise
    '''
    while tb.tb_next:
        tb = tb.tb_next
    frame = tb.tb_frame
    code = frame.f_code
    argcount = code.co_argcount
    if code.co_flags & 4:  # *args
        argcount += 1
    if code.co_flags & 8:  # **kwargs
        argcount += 1
    names = code.co_varnames[:argcount]
    params = {}
    for name in names:
        params[name] = frame.f_locals.get(name, '<deleted>')
    return params


def get_author_info(obj, terms=None):
    """
    Tries to get author and version number from object function or module in the order:
    func doc string, mod variable, mod doc string.
    """
    import inspect
    if terms is None:
        terms = ['author', 'version']

    result = {}
    # 1st - parse doc string for variables
    if inspect.isfunction(obj):
        result = parse_doc_string(obj, ['@%s' % t for t in terms])
    if result:
        result['infoFound'] = 'function doc'
        return result

    # 2nd - if that doesn't work look up module vars __author__ & __version__
    mod = inspect.getmodule(obj)

    for mem in inspect.getmembers(mod):
        for t in terms:
            if '__' + t + '__' == mem[0]:
                result[t] = mem[1]
    if result:
        result['infoFound'] = 'module'
        return result

    # 3rd - if those are not present parse the module doc string
    result = parse_doc_string(mod, ['@' + t for t in terms])
    if result:
        result['infoFound'] = 'module doc'
        return result

    return result


def parse_doc_string(obj, terms):
    """
    To look for terms like '@author' or '@version' in functions or modules __doc__
    """
    result = {}
    if isinstance(terms, STRING_TYPES):
        terms = [terms]
    if not obj.__doc__:
        return result
    # browse doc string by lines
    for line in [line.lower() for line in obj.__doc__.split('\n')]:
        # and by term
        for term in terms:
            if term not in line:
                continue
            # print('line: ' + str(line))
            # split at term, take latter part and strip spaces
            value = line.split(term)[1].strip()
            # print('value: ' + str(value))
            # get rid of : or =
            if value[0] == '=':
                value = value[1:].strip()
            if value[0] == ':':
                value = value[1:].strip()
            # collect by removing @ from term if present
            if term[0] == '@':
                result[term[1:]] = value
            else:
                result[term] = value
    return result


def get_module_basename(obj):
    """
    Gets the module short name.
    If run from __main__ it tries to get it from the filename or sys.argv[0].

    :param object obj: Either a module or class.
    :rtype: str
    """
    if _is_module(obj):
        mod_name = obj.__name__
    else:
        try:
            mod_name = obj.__module__
        except AttributeError as error:
            raise AttributeError('Could not get __module__ from object %s\n  %s' % (obj, error))

    if mod_name == '__main__':
        try:
            script_path = sys.modules['__main__'].__file__
        except AttributeError as error:
            if os.path.isfile(sys.argv[0]):
                script_path = sys.argv[0]
            else:
                raise AttributeError('Could not get module name from '
                                     '%s "__main__"!\n  %s' % (obj, error))

        base, ext = os.path.splitext(os.path.basename(script_path))
        if not ext.lower().startswith('.py'):
            log.warn('Got module basename for "%s" from file.\n'
                     '  Extension is: "%s" Is that alright?!?' % (obj, ext))
    else:
        base = mod_name.split('.')[-1]

    return base


def _is_module(obj):
    return isinstance(obj, types.ModuleType)


rel = reload_
