"""
This packages contains the available python widgets:

    - PyCodeEdit
    - PyInteractiveConsole

"""
from .code_edit import GenCodeEditBase, GenCodeEdit

# todo PyOutlineTreeWidget is deprecated and should be removed soon.



__all__ = [
    'GenCodeEdit',
    'GenCodeEditBase'
]
