"""
inherit module for convenient creation of environment specific derived classes
"""
import os
import sys
import inspect

# hold all modules that are registered for fallback mechanism
__FALLBACK_MODULES__ = []
__FALLBACK_PATHS__ = []
__PATCHED_MODS__ = {}

# "six" might be in packages that need routing. lets stick to builtins!
PY3 = sys.version_info.major == 3
if PY3:
    string_types = str,
else:
    string_types = basestring,


def register_path(path):
    if path not in __FALLBACK_PATHS__ and os.path.isdir(path):
        # need to scan the folder for
        __FALLBACK_PATHS__.append(path)
        for item in os.listdir(path):
            full_path = os.path.join(path, item)
            mod_name = None
            if os.path.isfile(full_path):
                mod_name = os.path.splitext(item)[0]
            elif os.path.isdir(full_path):
                mod_name = item

            if mod_name and mod_name not in __FALLBACK_MODULES__:
                __FALLBACK_MODULES__.append(mod_name)


def get_calling_module(stack_number=2):
    stack = inspect.stack()
    frame = stack[stack_number]
    name = frame[3]
    module = stack[stack_number][0].f_globals["__name__"]
    return name, module


def empty_func():
    print("Parent function not found!")


class FallbackRoot(object):
    def __getattr__(self, item):
        _name, module = get_calling_module()
        pr = self.__get_root(item, module)
        if pr:
            return pr
        else:
            return None

    def __get_root(self, name, module):
        split_names = module.split("_fb_level_")
        if len(split_names) > 1:
            parent_name = split_names[0]
            fb_module = FallbackMaster.get_module(parent_name)
            if fb_module:
                if name in fb_module.bases:
                    return fb_module.bases[name]
                elif name in fb_module.module.__dict__:
                    return fb_module.module.__dict__[name]
        else:
            # actually here we can only be when in inheritance system,
            # so the parent module allways need to be sublevel.
            return None

        return None


sys.modules["inherit.root"] = FallbackRoot()
if PY3:
    from inherit import root
else:
    root = sys.modules["inherit.root"]


class FallbackDistribute(object):

    @property
    def parent(self):
        name, module = get_calling_module()
        pr = self.__get_parent(name, module)
        if pr:
            return pr
        else:
            return empty_func

    def __getattr__(self, item):
        _name, module = get_calling_module()
        pr = self.__get_parent(item, module)
        if pr:
            return pr
        else:
            return object

    def __get_parent(self, name, module):
        split_names = module.split("_fb_level_")
        if len(split_names) > 1:
            parent_name = split_names[0]
            fb_module = FallbackMaster.get_module(parent_name)
            if fb_module and module in fb_module.children and fb_module.children[module].parent:
                # now need to go up in hierarchy to find the thing to return
                current_module = fb_module.children[module]

                while hasattr(current_module, "parent"):
                    override = current_module.parent.get_backup(name)
                    if override:
                        return override
                    else:
                        current_module = current_module.parent

                return None
        else:
            # actually here we can only be when in inheritance system,
            # so the parent module allways need to be sublevel.
            return None

        return None


sys.modules["inherit.base"] = FallbackDistribute()
if PY3:
    from inherit import base
else:
    base = sys.modules["inherit.base"]


def super_override(t, val=None):
    """
    Need special handling of super type in modules,
    where we do override. Without it python got cought in infinite loop.
    """
    type_name = t.__module__ + "." + t.__name__
    final_type = t
    if FallbackMaster.super_known(type_name):
        stack = inspect.stack()
        type_file = stack[1][1]
        new_type = FallbackMaster.get_super(type_name, type_file)
        if new_type:
            final_type = new_type
    if not val:
        return super(final_type)
    else:
        return super(final_type, val)


class FalbackBase(object):

    def __init__(self, path, name, module):
        self._module = module
        self._child = None
        self._name = name
        self._bases = {}
        self._path = path

    @property
    def name(self):
        return self._name

    @name.setter
    def name(self, value):
        self._name = value

    @property
    def base_name(self):
        if "." in self.name:
            # loading sys module, we already have parent module loaded, so need to find it first
            split_module_names = self.name.split(".")
            return split_module_names[-1]
        else:
            # loading root module need to find is sys.path
            return self.name

    @property
    def bases(self):
        return self._bases

    @property
    def module(self):
        return self._module

    @module.setter
    def module(self, value):
        self._module = value

    @property
    def child(self):
        return self._child

    @child.setter
    def child(self, value):
        self._child = value

    def backup(self, thing_name):
        if thing_name in self._module.__dict__:
            if thing_name not in self._bases or not self._bases[thing_name]:
                the_thing = self._module.__dict__[thing_name]
                FallbackMaster.handle_super(the_thing, self)
                self._bases[thing_name] = the_thing

    def get_backup(self, thing_name):
        if thing_name in self._bases:
            pass
        elif thing_name in self._module.__dict__:
            self.backup(thing_name)
        else:
            self._bases[thing_name] = None
        return self._bases[thing_name]

    @property
    def path(self):
        return self._path

    def imp(self):
        self._module = FallbackMaster.imp_module(
            self.base_name, self._name, [self._path])
        return self._module


class FallbackModule(FalbackBase):

    def __init__(self, path, name, module=None, parent=None):
        super(FallbackModule, self).__init__(path, name, module)
        self._parent = parent
        parent.child = self
        self._root = None

    @property
    def parent(self):
        return self._parent

    @parent.setter
    def parent(self, value):
        self._parent = value

    @property
    def root(self):
        if not self._root:
            self._root = self.parent
            while hasattr(self._root, 'parent') and self._root.parent:
                self._root = self._root.parent
        return self._root

    def imp(self):
        self._module = FallbackMaster.imp_module(
            self.root.base_name, self._name, [self._path])
        if self._module.__name__ in sys.modules:
            del sys.modules[self._module.__name__]

        # to merge modules we need actually two parents
        # 1. the actual root
        # 2. parent which we are overriding,
        #    can be the same as the root, but not necessarily!
        master_ingore = FallbackMaster.ignore
        for val in self._module.__dict__:
            # value is default dict or in target module is imported
            if val in master_ingore or val in self.root.import_nodes:
                continue

            # value not in target dict, skipping
            if val not in self.root.module.__dict__:
                continue

            thing = self._module.__dict__[val]
            # we dont merge bultins, bound methods or whole modules.
            if (inspect.isbuiltin(thing) or inspect.ismethod(thing) or
                    inspect.ismodule(thing)):
                continue

            if inspect.isclass(thing) or inspect.isfunction(thing):
                # class or function got imported in current module, so ignoring
                if (thing.__module__ != self._module.__name__ or
                        self.root.module.__dict__[val].__module__ !=
                        self.root.module.__name__):
                    continue

            # ok, now it seems we can override stuff to parent module
            # as said, this has to be two step job: patch it in root module,
            # but figure out the parent, to support hierarchy
            current_parent = self.parent
            while hasattr(current_parent, 'parent') and current_parent.parent:
                if val in current_parent.parent.module.__dict__:
                    current_parent = current_parent.parent
                    break
                else:
                    current_parent = current_parent.parent

            # at this point we know who is immediate parent of the thing
            # and we can start replacing. first: back it up
            current_parent.backup(val)
            self.root.replace(val, thing)

        if self._module:
            self._module.__fallback__ = self

        global __PATCHED_MODS__
        __PATCHED_MODS__[self.root.name] = self.root._module

        return self._module


class FallbackRootModule(FalbackBase):

    def __init__(self, path, name, module=None):
        super(FallbackRootModule, self).__init__(path, name, module)
        self._children = {}
        self._import_nodes = None

    def add_child(self, path):
        child_name = (self.name + "_fb_level_" +
                      str(len(self._children) + 1).zfill(2))
        new_child = FallbackModule(path, child_name, parent=self.last_child)
        self.children[new_child.name] = new_child
        return new_child

    def get_sub_module_paths(self, name):
        all_paths = []
        import imp

        all_paths.append(os.path.join(self.path, self.base_name))
        act_module = self
        while act_module.child:
            fp = None
            try:
                mod_path = os.path.join(act_module.child.path, self.base_name)
                fp, _pathname, _description = imp.find_module(name, [mod_path])
                all_paths.append(mod_path)
            except Exception:
                pass
            finally:
                if fp:
                    fp.close()

            act_module = act_module.child

        return all_paths

    @property
    def children(self):
        return self._children

    @property
    def import_nodes(self):
        if not self._import_nodes:
            self._import_nodes = []
            self.__get_import_nodes()
        return self._import_nodes

    @property
    def last_child(self):
        if not self.child:
            return self

        current = self.child
        while current.child:
            current = current.child

        return current

    def replace(self, thing_name, thing):
        if thing_name not in self._bases:
            self.backup(thing_name)

        if thing_name in self._module.__dict__:
            self._module.__dict__[thing_name] = thing
            if hasattr(thing, "__module__"):
                thing.__module__ = self.name

    def __get_import_nodes(self):
        import ast
        path = os.path.splitext(self.module.__file__)[0] + '.py'
        with open(path) as file_obj:
            a = ast.parse(file_obj.read())

        for node in a.body:
            n_type = type(node)
            if n_type == ast.Import or n_type == ast.ImportFrom:
                self.__analyze_node(node)

    def __analyze_node(self, node):
        for name in node.names:
            if name.asname:
                self._import_nodes.append(name.asname)
            else:
                self._import_nodes.append(name.name)


class FallbackMaster(object):
    # need to store module information in some sort of hierarchy,
    # so i can easily move up when searching, but also probably move down?
    # I'm not exactly sure what I should do.
    _module_hierarchy = {}
    _super_hierarchy = {}
    ignore = ["__builtins__", "__doc__", "__file__", "__name__", "__package__",
              "__path__", '__loader__', '__spec__', '__cached__']

    @staticmethod
    def handle_super(obj, fb_module):
        if isinstance(obj, type):
            obj_file = os.path.splitext(fb_module._module.__file__)[0].lower()
            if hasattr(fb_module, "root"):
                mod_name = fb_module.root._module.__name__
            else:
                mod_name = fb_module._module.__name__

            full_name = mod_name + "." + obj.__name__
            if "super" not in fb_module._module.__dict__:
                fb_module._module.__dict__["super"] = super_override

            if full_name not in FallbackMaster._super_hierarchy:
                FallbackMaster._super_hierarchy[full_name] = {}

            FallbackMaster._super_hierarchy[full_name][obj_file] = obj

    @staticmethod
    def super_known(name):
        return name in FallbackMaster._super_hierarchy

    @staticmethod
    def get_super(name, path):
        file_path = os.path.splitext(path)[0].lower()

        if file_path not in FallbackMaster._super_hierarchy[name]:
            return None

        return FallbackMaster._super_hierarchy[name][file_path]

    @staticmethod
    def module_known(name):
        return name in FallbackMaster._module_hierarchy

    @staticmethod
    def get_module(name):
        if name in FallbackMaster._module_hierarchy:
            return FallbackMaster._module_hierarchy[name]
        else:
            return None

    @staticmethod
    def create_hierarchy(name, paths):
        """
        Precreate module hierarchy to load from, so when loading submodules,
            the parent override modules doesn't have to be initialized.
        :param name: module name
        :param paths: array with paths where to look for
        :return: module override hierarchy, none if there is no hierarchy
        """
        if len(paths) == 0 or len(paths) == 1:
            return None

        for path in paths:
            if name not in FallbackMaster._module_hierarchy:
                # module not yet registered at all, so need to create it
                FallbackMaster._module_hierarchy[name] = FallbackRootModule(
                    path, name)
            else:
                # module there, so just add a new one to the chain
                FallbackMaster._module_hierarchy[name].add_child(path)
        if name in FallbackMaster._module_hierarchy:
            return FallbackMaster._module_hierarchy[name]
        else:
            return None

    @staticmethod
    def imp_module(search_name, import_name, paths):
        import imp

        fp, pathname, description = imp.find_module(search_name, paths)
        # try:
        module = imp.load_module(import_name, fp, pathname, description)
        # except:
        pass
        # finally:
        if fp:
            fp.close()

        if not module:
            raise ImportError("Module named %s cannot be found in search path: %s" %
                              (import_name, ", ".join(paths)))

        return module


class FallbackInitializeLoader(object):
    def __init__(self, path=None):
        self._path = path

    def load_module(self, name):
        if name not in sys.modules:
            # getting module paths is little bit mor trickier,
            # because modules are not loaded when
            # submodules are being initialized, so actually need to
            # pre-create the structure before any loading starts
            search_name = name
            if "." in name:
                # loading sys module, we alread have parent module loaded,
                # so need to find it first
                split_module_names = name.split(".")
                sub_list = split_module_names[:-1]
                parent_module_name = ".".join(sub_list)
                if not FallbackMaster.module_known(parent_module_name):
                    # if parent module not in module hierarchy,
                    # it seems the paths has to be determined some other way
                    paths = [self._path]
                else:
                    paths = FallbackMaster.get_module(
                        parent_module_name).get_sub_module_paths(split_module_names[-1])
                search_name = split_module_names[-1]
            else:
                # loading root module need to find is sys.path
                paths = self.find_in_sys_path(name)
            hierarchy_module = FallbackMaster.create_hierarchy(name, paths)

            if len(paths) == 1:
                # it was only found in one path, so actually can import int and
                # don't care more, since there are no overrides
                FallbackMaster.imp_module(search_name, name, [paths[0]])

            elif len(paths) == 0:
                raise ImportError(
                    "Module named %s cannot be found in search path." % name)

            else:
                # ok, we are in place where, means we have module with
                # more paths available.now we should start importing and
                # most importantly we should go from back to front
                while hierarchy_module:
                    hierarchy_module.imp()
                    hierarchy_module = hierarchy_module.child

        return sys.modules[name]

    def find_in_sys_path(self, name):
        init_py = "__init__" + os.extsep + "py"
        py_file = name + os.extsep + "py"

        paths = []

        for directory in sys.path:
            if (not isinstance(directory, string_types) or
                    not os.path.isdir(directory)):
                continue

            subdir = os.path.join(directory, name)
            initfile = os.path.join(subdir, init_py)
            if (subdir not in paths and
                (os.path.isfile(initfile) or
                 os.path.isfile(os.path.join(directory, py_file)))):
                paths.append(directory)
                break

        for directory in __FALLBACK_PATHS__:
            if (not isinstance(directory, string_types) or
                    not os.path.isdir(directory)):
                continue

            subdir = os.path.join(directory, name)
            initfile = os.path.join(subdir, init_py)
            if (subdir not in paths and
                (os.path.isfile(initfile) or
                 os.path.isfile(os.path.join(directory, py_file)))):
                paths.append(directory)

        return paths


class _FolderCache(object):
    _cache = dict()

    @staticmethod
    def is_valid(name, path):
        lw_path = path.lower()
        if lw_path not in _FolderCache._cache:
            # allways init empty dict
            _FolderCache._cache[lw_path] = {"files": set(), "folders": set()}
            if not os.path.exists(lw_path):
                return False
            for fd in os.listdir(lw_path):
                full_path = os.path.join(lw_path, fd)
                if os.path.isfile(full_path):
                    _FolderCache._cache[lw_path]["files"].add(fd)
                elif os.path.isdir(full_path):
                    _FolderCache._cache[lw_path]["folders"].add(fd)

        return (name + ".py" in _FolderCache._cache[lw_path]["files"] or
                name in _FolderCache._cache[lw_path]["folders"])


class MetaImporter(object):
    def __init__(self):
        self.name = 'inherit'

    def find_module(self, fullname, path=None):
        global __FALLBACK_MODULES__
        for mod in __FALLBACK_MODULES__:
            if fullname.startswith(mod + '.'):
                if not path:
                    return None

                _parent_name, child_name = fullname.rsplit('.', 1)
                for one_path in path:
                    if _FolderCache.is_valid(child_name, one_path):
                        # when loading submodule, this will be little bit
                        # more trickier, because i need to look into folders
                        # in predefined hierarchy...
                        # well first i need to somehow define the hierarchy
                        # while loading the master module
                        _loader = FallbackInitializeLoader(one_path)
                        if PY3:
                            _loader.load_module(fullname)
                        return _loader

            elif fullname == mod:
                _loader = FallbackInitializeLoader()
                if PY3:
                    _loader.load_module(fullname)
                return _loader

    def find_spec(self, fullname, path=None, _some=None):
        _loader = self.find_module(fullname, path)
        if _loader is not None:
            module = _loader.load_module(fullname)
            return module.__spec__


def create_meta_loader():
    _importer = MetaImporter()
    if PY3:
        # FIXME: appending the Importer in Python 3 will never trigger it
        # prepending it will make an import override our changes :(
        # https://stackoverflow.com/q/57361482/469322
        sys.meta_path.append(_importer)
        # sys.meta_path.insert(0, MetaImporter())
    else:
        sys.meta_path.append(_importer)


create_meta_loader()
