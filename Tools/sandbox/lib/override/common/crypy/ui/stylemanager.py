import inherit

class StyleManager(inherit.base.StyleManager):

    def __init__(self):
        super(StyleManager, self).__init__()

    @property
    def default_style_name(self):
        return "Sandbox"