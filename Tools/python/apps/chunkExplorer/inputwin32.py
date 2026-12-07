"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from ctypes import *

KEYEVENTF_EXTENDEDKEY	= 0x0001
KEYEVENTF_KEYUP			= 0x0002

VK_NUMLOCK				= 0x90

windll.user32.keybd_event(VK_NUMLOCK, 0x45, KEYEVENTF_EXTENDEDKEY | 0, 0)
windll.user32.keybd_event(VK_NUMLOCK, 0x45, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0)

windll.user32.keybd_event(ord('A'), 0x45, KEYEVENTF_EXTENDEDKEY | 0, 0)
windll.user32.keybd_event(ord('A'), 0x45, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0)

