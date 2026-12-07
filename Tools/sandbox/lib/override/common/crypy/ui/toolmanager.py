import inherit


class ToolManager(inherit.base.ToolManager):

    def __init__(self):
        super(ToolManager, self).__init__()

    @property
    def docking_enabled(self):
        # Don't need to handle docking ourselves within sandbox.
        return False