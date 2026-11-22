#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""
Main server script for a pyqode.python backend. You can directly use this
script in your application if it fits your needs or use it as a starting point
for writing your own server.

::

    usage: server.py [-h] [-s [SYSPATH [SYSPATH ...]]] port

    positional arguments:
      port                  the local tcp port to use to run the server

    optional arguments:
      -h, --help            show this help message and exit
      -s [SYSPATH [SYSPATH ...]], --syspath [SYSPATH [SYSPATH ...]]

"""
import argparse
import logging
import sys
import os

if __name__ == '__main__':
    """
    Server process' entry point
    """
    logging.basicConfig()
    # setup argument parser and parse command line args
    parser = argparse.ArgumentParser()
    parser.add_argument("port", help="the local tcp port to use to run the server")
    parser.add_argument('-s', '--syspath', nargs='*')
    args = parser.parse_args()

    # add user paths to sys.path
    if args.syspath:
        for path in args.syspath:
            if path not in sys.path:
                sys.path.append(path)

    from pyqode.core import backend

    # to import custom code completion, but without importing whole console ecosystem.
    path_to_code_completion = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(sys.argv[0]))), "workers")
    sys.path.insert(0, path_to_code_completion)
    from code_completion import CustomJediCompletionProvider
    sys.path.remove(path_to_code_completion)

    # setup completion providers
    backend.CodeCompletionWorker.providers.append(CustomJediCompletionProvider())
    backend.CodeCompletionWorker.providers.append(backend.DocumentWordsProvider())

    # starts the server
    backend.serve_forever(args)
