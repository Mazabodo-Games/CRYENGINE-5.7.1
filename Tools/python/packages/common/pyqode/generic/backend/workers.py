#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""
Contains the worker classes/functions executed on the server side.
"""
import logging
import os
import tempfile

import codeintel
import threading

from pyqode.core.share import Definition
import tinycss
from tinycss.css21 import RuleSet, VariableDefinitionRule, FunctionRule, MixinRule
from tinycss.tokenizer import tokenize_flat

from codeintel2.common import CodeIntelError, EvalTimeout, LogEvalController, TRG_FORM_CPLN, TRG_FORM_CALLTIP, TRG_FORM_DEFN
from codeintel2.manager import Manager
from codeintel2.environment import SimplePrefsEnvironment
from codeintel2.util import guess_lang_from_path

import sass

QUEUE = {}  # views waiting to be processed by codeintel


def _logger():
    """
     Returns the module's logger
    """
    return logging.getLogger('myapp')


def calltips(request_data):
    """
    Worker that returns a list of calltips.

    A calltips is a tuple made of the following parts:
      - module_name: name of the module of the function invoked
      - call_name: name of the function that is being called
      - params: the list of parameter names.
      - index: index of the current parameter
      - bracket_start

    :returns tuple(module_name, call_name, params)
    """
#     mgr = codeintel_manager()
#     
#     code = request_data['code']
#     line = request_data['line'] + 1
#     column = request_data['column']
#     path = request_data['path']
#     # encoding = request_data['encoding']
#     encoding = 'utf-8'
#     buf = mgr.buf_from_content(content, "SCSS", env, path or "<Unsaved>", encoding)
#     # use jedi to get call signatures
#     
#     script = jedi.Script(code, line, column, path, encoding)
#     signatures = script.call_signatures()
#     for sig in signatures:
#         results = (str(sig.module_name), str(sig.name),
#                    [p.description for p in sig.params], sig.index,
#                    sig.bracket_start, column)
#         # todo: add support for multiple signatures, for that we need a custom
#         # widget for showing calltips.
#         return results
    return []


#def goto_assignments(request_data):
#    """
#    Go to assignements worker.
#    """
#    code = request_data['code']
#    line = request_data['line'] + 1
#    column = request_data['column']
#    path = request_data['path']
#    # encoding = request_data['encoding']
#    encoding = 'utf-8'
#    script = jedi.Script(code, line, column, path, encoding)
#    try:
#        definitions = script.goto_assignments()
#    except jedi.NotFoundError:
#        pass
#    else:
#        ret_val = [(d.module_path, d.line - 1 if d.line else None,
#                    d.column, d.full_name)
#                   for d in definitions]
#        return ret_val


#_old_definitions = {}

def scss_extract_colors(request_data):
    tokenized_data = tokenize_flat(request_data['code'])    
    # have data tokenize,d thus need to go trough them and do colors
    # each color need to have type defined, and position so we know where to change it
   
    colors = []
    in_color = False
    tokenized_data = iter(tokenized_data)
    try:
         for t in tokenized_data:
                if t.type == 'FUNCTION' and t.value in ['rgb(','rgba(','hsv(','hsva(']:
                    color = {'type' : t.value, 'column_start' : t.column - 1}
                    function_type = t.value
                    color_values = []
                    t = next(tokenized_data)
                    while t:
                        if t.type == 'INTEGER':
                            color_values.append(t.value)
                        elif t.type == ')':
                            color['column_end'] = t.column 
                            break
                        t = next(tokenized_data)
                    color['values']= color_values
                    colors.append(color)
                elif t.type == 'HASH':
                    color = {'type' : '#', 'column_start' : t.column-1, 'color': t.value, 'column_end': (t.column - 1 + len(t.value))}
                    colors.append(color)        
    except  :
        colors = []
   
    return { 'colors': colors, 'line' : request_data['line'] }
        

def _scss_extract_def(d):    
    # use full name for import type
    if isinstance(d, RuleSet):
        icon = 'align-justify'
        name = d.selector.as_css()
    elif isinstance(d, FunctionRule):
        icon = 'chain'
        name = d.function.as_css()
    elif isinstance(d, VariableDefinitionRule):
        icon = 'code'
        name = d.name
    elif isinstance(d, MixinRule):
        icon = 'plug'
        name = d.mixin.as_css()
    else:
        return None

    
    definition = Definition(name, d.line-1, d.column-1, 'fa.'+icon)

    if isinstance(d, RuleSet):
        try:
            for sub_d in d.declarations:
                new_declaration = _scss_extract_def(sub_d)
                if new_declaration: definition.add_child(new_declaration)
        except (AttributeError, IndexError):
            pass
    return definition


def scss_compile(request_data):
    compilation_ok = True
    try:
        if 'path' in request_data:
            f = open(request_data['target_path'],'w')
            f.write(request_data['code'])
            f.close()
            compiledQss = sass.compile(filename=request_data['path'])    
        else:
            compiledQss = sass.compile(string=request_data['code'])    
    except  :
        compilation_ok = False
        compiledQss = ''
    if compilation_ok and 'save' in request_data and (os.path.exists(request_data['save']) or  os.access(os.path.dirname(request_data['save']), os.W_OK)):
        parent_folder = os.path.dirname(request_data['save'])
        if not os.path.exists(parent_folder):
            os.makedirs(parent_folder)
        f = open(request_data['save'],'w')
        f.write(compiledQss)
        f.close()

    return {'status': compilation_ok, 'data': compiledQss}

def scss_defined_names(request_data):
    """
    Returns the list of defined names for the document.
    """
    global _old_definitions
    ret_val = []
    path = request_data['path']    
    parser = tinycss.make_parser('page3')
    toplvl_definitions = parser.parse_stylesheet(request_data['code'])    

    for d in toplvl_definitions.rules:
        definition = _scss_extract_def(d)
        if definition:  ret_val.append(definition)

    _logger().debug("Document structure changed %s")
    ret_val = [d.to_dict() for d in ret_val]
    return ret_val



ICON_CLASS = ('code-class', ':/pyqode_python_icons/rc/class.png')
ICON_FUNC = ('code-function', ':/pyqode_python_icons/rc/func.png')
ICON_FUNC_PRIVATE = ('code-function', ':/pyqode_python_icons/rc/func_priv.png')
ICON_FUNC_PROTECTED = ('code-function',
                       ':/pyqode_python_icons/rc/func_prot.png')
ICON_NAMESPACE = ('code-context', ':/pyqode_python_icons/rc/namespace.png')
ICON_VAR = ('code-variable', ':/pyqode_python_icons/rc/var.png')
ICON_KEYWORD = ('quickopen', ':/pyqode_python_icons/rc/keyword.png')


#def icon_from_typename(name, icon_type):
#    """
#    Returns the icon resource filename that corresponds to the given typename.

#    :param name: name of the completion. Use to make the distinction between
#        public and private completions (using the count of starting '_')
#    :pram typename: the typename reported by jedi

#    :returns: The associate icon resource filename or None.
#    """
#    ICONS = {
#        'CLASS': ICON_CLASS,
#        'IMPORT': ICON_NAMESPACE,
#        'STATEMENT': ICON_VAR,
#        'FORFLOW': ICON_VAR,
#        'FORSTMT': ICON_VAR,
#        'WITHSTMT': ICON_VAR,
#        'GLOBALSTMT': ICON_VAR,
#        'MODULE': ICON_NAMESPACE,
#        'KEYWORD': ICON_KEYWORD,
#        'PARAM': ICON_VAR,
#        'ARRAY': ICON_VAR,
#        'INSTANCEELEMENT': ICON_VAR,
#        'INSTANCE': ICON_VAR,
#        'PARAM-PRIV': ICON_VAR,
#        'PARAM-PROT': ICON_VAR,
#        'FUNCTION': ICON_FUNC,
#        'DEF': ICON_FUNC,
#        'FUNCTION-PRIV': ICON_FUNC_PRIVATE,
#        'FUNCTION-PROT': ICON_FUNC_PROTECTED
#    }
#    ret_val = None
#    icon_type = icon_type.upper()
#    # jedi 0.8 introduced NamedPart class, which have a string instead of being
#    # one
#    if hasattr(name, "string"):
#        name = name.string
#    if icon_type == "FORFLOW" or icon_type == "STATEMENT":
#        icon_type = "PARAM"
#    if icon_type == "PARAM" or icon_type == "FUNCTION":
#        if name.startswith("__"):
#            icon_type += "-PRIV"
#        elif name.startswith("_"):
#            icon_type += "-PROT"
#    if icon_type in ICONS:
#        ret_val = ICONS[icon_type]
#    elif icon_type:
#        _logger().warning("Unimplemented completion icon_type: %s", icon_type)
#    return ret_val

_ci_mgr_ = None
def codeintel_manager():
    global _ci_mgr_

    mgr = None

    if _ci_mgr_ is not None:       
        return _ci_mgr_

    if mgr is None:
   

        for thread in threading.enumerate():
            if thread.name == "CodeIntel Manager":
                thread.finalize()  # this finalizes the index, citadel and the manager and waits them to end (join)
        mgr = Manager(
            extra_module_dirs=None,
            db_base_dir=None,  # os.path.expanduser(os.path.join('~', '.codeintel', 'databases', folders_id)),
            db_catalog_dirs=[],
            db_import_everything_langs=None,
        )
        mgr.upgrade()
        mgr.initialize()

        # Connect the logging file to the handler
#        condeintel_log_filename = os.path.join(codeintel_database_dir, 'codeintel.log')
#        condeintel_log_file = open(condeintel_log_filename, 'w', 1)
#        codeintel_log.handlers = [logging.StreamHandler(condeintel_log_file)]
        
        _ci_mgr_ = mgr
    return mgr

class CodeInteProvider:
    """
    Provides code completion using the awesome `jedi`_  library

    .. _`jedi`: https://github.com/davidhalter/jedi
    """
    @staticmethod
    def complete(code, line, column, path, encoding, mime_type, prefix, abs_pos):
        """
        Completes python code using CodeIntel

        :returns: a list of completion.
        """
      #  sys.stderr.write('Failed to get completions from provider')
        ret_val = []
        mgr = codeintel_manager()
      
        env = None    
        lang = None
        
        if path is not None:
            import textinfo
            ti = textinfo.textinfo_from_filename(path)
            if lang is None:
                lang = ti.langinfo.name    
        
            
        
        buf = mgr.buf_from_content(code, lang, env, path or "<Unsaved>", encoding)
        trg = buf.trg_from_pos(abs_pos)

        # - Get completions at that trigger. See also
        #   Buffer.async_eval_at_trg(), Buffer.calltips_from_trg().
        
        cplns = buf.cplns_from_trg(trg) 
        for completion in cplns:
            ret_val.append({'name': completion[1]})        
        
        return ret_val