"""
Copyright 2001-2017 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import smtplib
import threading
import traceback
from functools import partial
from email import encoders
from email.utils import formatdate
from email.mime.base import MIMEBase
from email.mime.text import MIMEText
from email.mime.multipart import MIMEMultipart

import crypy.config
from crypy import log
from crypy.util import five


FONT = 'Calibri'


def send(subject, msg, send_to=None, send_from=None, attach=None,
         html=True, font=None, threaded=True):
    """
    Send an email, assuming you are on the company intranet.

    :param basestr subject: The subject of the email.
    :param str msg: The message text of the email.
    :param list send_to: The email adress to send the email to. This can be more than
        one person so you have to add the emails in a list. If omitted it will
        default to crypy.config.Config().default_mail_to
    :param str send_from: Who is sending the email. If omitted the user that is logged
        in on this computer will be used as the sender.
    :param list attach: Files to attach to the mail
    :param bool html: If False it will be simple plain text/currently only with non
        attachment mails.
    :param str font: Optional: The font to use.
    :param bool threaded: Calling the smtp server may take a moment.
        To not interrupt the user this is done in a thread by default.

    example::

        crypy.mail.send('hi', "you're doing a job.", 'martinth')

    """
    send_from = _get_from(send_from)
    send_to = _get_to(send_to)

    if attach:
        msg = _make_attachment_mail(send_from, send_to, subject, msg, attach)
    else:
        msg = _make_mail(send_from, send_to, subject, msg, html, font)

    _send(send_from, send_to, msg, threaded)


def _make_mail(send_from, send_to, subject, msg, html=True, font=None):
    if font is None:
        font = FONT

    if html:
        msg = msg.replace('\n', '<br>')
        msg = ('Content-Type: text/html; charset=ISO-8859-1\nMIME-Version: 1.0\n'
               'From: %s\nTo: %s\nSubject: %s\n\n'
               '<font face="%s">%s</font>'
               % (send_from, ", ".join(send_to), subject, font, msg))
    else:
        msg = ('From: %s\nTo: %s\nSubject: %s\n\n %s' % (send_from, ", ".join(send_to), subject, msg))

    return msg


def _make_attachment_mail(send_from, send_to, subject, msg_text, attach=None):
    msg = MIMEMultipart()
    msg['From'] = send_from
    msg['To'] = ', '.join(send_to)
    msg['Date'] = formatdate(localtime=True)
    msg['Subject'] = subject
    msg.attach(MIMEText(msg_text))

    if isinstance(attach, five.STRING_TYPES):
        attach = [attach]

    for filename in attach:
        if os.path.isfile(filename):
            part = MIMEBase('application', "octet-stream")
            with open(filename, "rb") as fobj:
                part.set_payload(fobj.read())
            encoders.encode_base64(part)
            part.add_header('Content-Disposition', 'attachment; filename="%s"'
                            % os.path.basename(filename))
            msg.attach(part)

    return msg.as_string()


def _get_from(send_from):
    crypy_cfg = crypy.config.Config()
    if send_from is None:
        send_from = (os.getenv('USERNAME') + crypy_cfg.default_mail_ext)
    elif len(send_from.split('@')) == 1:
        send_from += crypy_cfg.default_mail_ext
    return send_from


def _get_to(send_to):
    crypy_cfg = crypy.config.Config()
    # send to default if empty
    if send_to is None or send_to == '' or send_to == []:
        send_to = [crypy_cfg.default_mailto]
    # or validate entries
    else:
        if isinstance(send_to, five.STRING_TYPES):
            send_to = [send_to]
        elif isinstance(send_to, tuple):
            send_to = list(send_to)

        # lower and remove empty
        send_to = [m.lower() for m in send_to if m != '']
        # remove duplicates
        send_to = list(set(send_to))

        # add company main address to strings without '@'
        for i in range(0, len(send_to)):
            if '@' not in send_to[i]:
                send_to[i] += crypy_cfg.default_mail_ext
    return send_to


def _send(send_from, send_to, msg, threaded=True):
    """
    Actually calls the smtp server to send the message text.
    By default calls it in a thread to keep from stalling the main thread.
    """
    if threaded:
        threading.Thread(target=partial(_send, send_from, send_to, msg, threaded=False)).start()
        return

    smtpsrv = crypy.config.Config().smtpsrv
    if not smtpsrv:
        raise RuntimeError('Cannot send mail! SMPT-server-adress not set in config!')

    try:
        smtp = smtplib.SMTP(smtpsrv)
    except Exception:
        log.error(traceback.format_exc().strip())
        raise RuntimeError('Failed creating SMTP server connection to "%s"' % smtpsrv)

    try:
        smtp.sendmail(send_from, send_to, msg)
    except Exception:
        log.error(traceback.format_exc().strip())
        raise RuntimeError('Failed sending mail over SMTP "%s" at "%s"' % (smtp, smtpsrv))

    smtp.quit()


if __name__ == '__main__':
    # test: send yourself some mails
    msg = "Hi! I've tested your mail module! Seems it works!! :D"
    sbj = 'test crypy.mail.send - '
    user = os.getenv('USERNAME')
    send(sbj + 'simple', msg, user, html=False)
    send(sbj + 'html', msg, user)
    send(sbj + 'attachment', msg, user, attach=__file__)
    send(sbj + 'attachments', msg, user, attach=[__file__, crypy.__file__])
