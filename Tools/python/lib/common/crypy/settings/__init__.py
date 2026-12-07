"""
crypy.settings provides an easy to use mechanism for saving and loading settings.

To declare a new settings class::

    import crypy.settings

    class ExampleToolSettings(crypy.settings.SettingsClass):
        # Firstly specify setting and default value
        number_of_lemmings = 10
        # Then specify metadata with setting member name + '_'
        number_of_lemmings_ = crypy.settings.IntSetting(
            name="Maximum Lemmings", user_editable=True,
            tooltip="The maximum number of lemmings allowed.")

        # Specifying the setting type and metadata is optional. paths_history_
        # will be generated dynamically.
        paths_history = ["./converted/", "./../"]

        auto_convert = False
        auto_convert_ = crypy.settings.BoolSetting(
            name="Auto Convert", tooltip="Automatically re-convert watched files on change.",
            user_editable=True, save_if_default=True)

.. note:: The type of the default value dictates the type of the setting.
    You cannot assign a different type to the setting than it's default's type.

To use::

    # Get and set just like a normal variable.
    ExampleToolSettings.number_of_lemmings += 1
    should_autoconvert = ExampleToolSettings.auto_convert
    ExampleToolSettings.paths_history.append("C:/Output")

    # Call save to save the settings to disk immediately. They will be loaded
    # automatically next time you run!
    # This is optional! Settings will autosave every few seconds.
    ExampleToolSettings.save()

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""

from .scope import EScope
from .settings_common import SettingsClass, SettingsManager
from .setting_types import (FloatSetting, IntSetting, BoolSetting, StringSetting,
                            DictSetting, ListSetting, RollingListSetting)
