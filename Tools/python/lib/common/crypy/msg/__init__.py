"""
Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os


CHAT_APP_NAME = 'Mattermost'
CHAT_EXECUTABLE = CHAT_APP_NAME + '.exe'
CHAT_TEMPLATE = 'https://matter.crytek.com/crytek/messages/@%s'
MAILTO_REG_KEY = 'mailto\\shell\\open\\command'
MAILTO_TEMPLATE = 'mailto:%s@crytek.com?subject=%s'


def is_chat_available():
    """
    Tell if the chat app executable exists.

    :rtype: bool
    """
    try:
        path = get_chat_executable()
        return os.path.isfile(path)
    except RuntimeError:
        return False


def get_chat_executable():
    """
    Return the path to the standard chat app.

    :rtype: str
    """
    path = os.path.join(os.environ['PROGRAMFILES'], CHAT_APP_NAME, CHAT_EXECUTABLE)
    if os.path.isfile(path):
        return path

    path = os.path.join(os.environ['PROGRAMFILES'], CHAT_APP_NAME, 'Desktop', CHAT_EXECUTABLE)
    if os.path.isfile(path):
        return path

    raise RuntimeError('Path to "%s" could not be found!' % CHAT_EXECUTABLE)


def chat_with(user_name):
    """
    Call the standard chat app with the given user selected.

    :param str user_name: Name of the user to chat with.
    """
    import subprocess
    subprocess.call([get_chat_executable(), CHAT_TEMPLATE % user_name])


def can_mailto():
    """Tell if one can use the sytem mailto handler to write emails."""
    import crypy.reg
    return crypy.reg.key_exists(MAILTO_REG_KEY, crypy.reg.HK.CR)


def write_mail(user_name, subject=''):
    """
    Open up new mail with standard mail app with given to-adress and subject set.
    :param str user_name: Name of the user to mail to.
    :param str subject: Optional subject of what the mail is supposed to be about.
    """
    import subprocess
    import crypy.reg
    mail_call = crypy.reg.get_value(MAILTO_REG_KEY, None, hkey=crypy.reg.HK.CR)
    arg = MAILTO_TEMPLATE % (user_name, subject)
    subprocess.call(mail_call.replace('%1', arg))


if __name__ == '__main__':
    # chat_with('eric')
    # write_mail('eric', "subject")
    pass
