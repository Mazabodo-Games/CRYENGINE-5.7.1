"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
import time

import crypy.util.str
from CrySide import QtWidgets, QtCore
from crypy.ui import CryIcon


MSG_THRESHOLD = 1.0


class ProgressWidget(QtWidgets.QWidget):
    def __init__(self, parent=None, breakable=True):
        super(ProgressWidget, self).__init__(parent)
        layout = QtWidgets.QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)

        self._breakable = breakable

        h_layout = QtWidgets.QHBoxLayout()
        h_layout.setContentsMargins(0, 0, 0, 0)
        self._progress = QtWidgets.QProgressBar(self)
        self._progress_stop_button = QtWidgets.QToolButton()
        self._progress_stop_button.setIcon(CryIcon("icons:Window/Window_Close.ico"))
        self._progress_stop_button.setIconSize(QtCore.QSize(16, 16))
        self._progress_stop_button.clicked.connect(self.break_progress)
        h_layout.addWidget(self._progress)
        h_layout.addWidget(self._progress_stop_button)
        layout.addLayout(h_layout)
        self._progress_stop_button.setVisible(self._breakable)

        self._progress_label = QtWidgets.QLabel()
        self._progress_label.setAlignment(QtCore.Qt.AlignCenter)
        layout.addWidget(self._progress_label)
        self.hide()
        self._thread = None

    def start(self, msg):
        self.show()
        self._progress_label.setText('')
        self._progress_label.show()
        self._progress_stop_button.setEnabled(True)
        self._progress.setValue(0)
        self._progress.setFormat('%s %%p%%' % msg)

    def end(self):
        self.hide()

    def break_progress(self):
        self._progress_stop_button.setEnabled(False)
        try:
            self._thread.stop()
        except AttributeError:
            pass

    def _on_progress_update(self, data):
        self._progress.setValue(data['percentage'])
        txt = '%i/%i - eta: %s' % (
            data['amount_current'], data['amount_total'], data['eta'])
        self._progress_label.setText(txt)

    def start_thread(self, thread, msg):
        self.start(msg)
        self._thread = thread
        thread.progress_update.connect(self._on_progress_update)
        thread.finished.connect(thread.deleteLater)
        thread.finished.connect(self.end)
        thread.start()

    def set_breakable(self, value):
        self._breakable = value
        self._progress_stop_button.setVisible(value)


class ProgressContext(object):
    """
    A progress checker context to use in looong loops with vast amounts of data.

    Calculates ETA, current percentage and calls your callback when time is due.
    Example::

        with Progress('doing things', update_func, amount_total) as progress:
            for x in heaps_of_things:
                do_stuff(x)
                progress.increment()
    """
    def __init__(self, msg, callback=None, amount_total=None, msg_threshold=None):
        """
        :param str msg: Message to send with the callback.
        :param function callback: Function to be called when the threshold time is
            reached. A dictionary with current state will be passed to it.
        :param int amount_total: Total amount of things you're going through.
            Must either be passed on init or just before the first check!
        :param float msg_threshold: Optional. Number of seconds before callback call.
            defaults to MSG_THRESHOLD 1 second.
        """
        self.msg = msg
        self._callback = callback or _default_callback
        self._amount_total = None
        self.set_amount_total(amount_total)
        self._msg_threshold = msg_threshold or MSG_THRESHOLD
        self.t0 = time.time()
        self._duration = 0.0
        self._percentage = 0.0
        self.amount_current = 0.0
        self.last_check = self.t0

        # : will be set true if the timeout was hit with the last check()
        self.triggered = False

    def increment(self, *args):
        """
        Check the progress and incrementing the count by 1.
        """
        result = self._check_time()
        self.amount_current += 1
        return result

    def update(self, amount_current):
        """
        Check the progress with passing a custom current amount.
        """
        self.amount_current = amount_current
        return self._check_time()

    def _check_time(self):
        now = time.time()
        if now - self.last_check > self._msg_threshold:
            self.triggered = True
            return self._on_triggered(now)
        else:
            self.triggered = False
            return True

    def _on_triggered(self, now):
        data = self._assemble_data(now)
        return self._callback(data)

    def _assemble_data(self, now):
        self.last_check = now
        self._duration = now - self.t0
        amount_total = self._amount_total or self.amount_current
        try:
            part = self.amount_current / amount_total
            self._percentage = part * 100.0
            eta = crypy.util.str.human_time(
                self._duration / part - self._duration, 1)
        except ZeroDivisionError:
            self._percentage = 0.0
            part = 0.0
            eta = 'x'

        msg = '%s %.1f%% (eta %s)' % (self.msg, self._percentage, eta)
        data = {'now': now, 'dur': self._duration, 'part': part,
                'amount_total': self._amount_total,
                'amount_current': self.amount_current,
                'msg': msg, 'percentage': self._percentage, 'eta': eta}

        return data

    def set_amount_total(self, amount):
        try:
            self._amount_total = float(amount)
        except TypeError:
            pass

    def is_amount_total_unset(self):
        return self._amount_total is None

    def __enter__(self):
        return self

    def __exit__(self, *_args):
        data = self._assemble_data(time.time())
        data['msg'] = '%s done (took %s)' % (self.msg, crypy.util.str.human_time(self._duration, 1))
        data['eta'] = 'done'
        self._callback(data)

    @property
    def percentage(self):
        return self._percentage

    @property
    def duration(self):
        return self._duration

    def __repr__(self):
        return '<ProgressContext %s/%s at %s>' % (
            self.amount_current, self._amount_total, hex(id(self)))


class ProgressThread(QtCore.QThread):
    """
    Stopable Abstract Thread class to be implemented with own run method override.
    """
    progress_update = QtCore.Signal(dict)

    def __init__(self, parent):
        super(ProgressThread, self).__init__(parent)
        self.stopped = False

    def progress_callback(self, data):
        self.progress_update.emit(data)
        return not self.stopped

    def stop(self):
        self.stopped = True


def _default_callback(data):
    """Super simple callback just to always have a backup."""
    print(data['msg'])


if __name__ == '__main__':
    # pylint: disable=ungrouped-imports
    from crypy.ui.widgets import _example_runner
    _example_runner.run_widgets()
