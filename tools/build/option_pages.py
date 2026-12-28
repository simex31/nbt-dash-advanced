# SPDX-License-Identifier: GPL-3.0-only
# The pages behind iDrive's OPTION button, written into a page's iDrive description (platform/idrive/option_pages.hpp
# runs them). As myNBT-iD4-Apps 1.3.3 does it on its Sport pages (tools/build/unit_settings.py: optionComponents on
# the page's own state, a button that opens a state of its own) and valinet's nbt-aacp (src/idrive/NbtAndroidAuto.xml:
# OPTION > Settings, buttons that open one page per topic, checkboxes, grey lines filled by the plugin, a Yes/No page).
#
# Every word on these pages comes from the text archive (textIdModel), as the page's own title does; the lines the
# plugin fills are raDataModels. Ids are given by the caller, so the page code can name them; add() refuses one that
# the description already uses.
import xml.etree.ElementTree as ET


class OptionPages:
    def __init__(self, root, first_text, page="10"):
        self.app = root.find("pluginApp")
        self.page = page
        self.next_text = first_text
        self.texts = {}          # text id -> words, for the text archive
        self.words = {}          # words -> text id
        self.used = {node.get("id") for node in self.app.iter() if node.tag != "property" and node.get("id")}
        self.actions, self.models, self.events, self.states = (
            self.app.find(k) for k in ("actions", "models", "events", "hmiStates"))

    def add(self, parent, tag, **attrs):
        node_id = attrs.get("id")
        if node_id is not None:
            if str(node_id) in self.used:
                raise ValueError(f"id {node_id} is used twice in the description")
            self.used.add(str(node_id))
        return ET.SubElement(parent, tag, {k: str(v) for k, v in attrs.items()})

    def text(self, words):
        if words not in self.words:
            self.words[words] = self.next_text
            self.texts[self.next_text] = words
            self.next_text += 1
        return self.words[words]

    def text_model(self, model, words):
        self.add(self.models, "textIdModel", id=model, textId=self.text(words), preinst="false")
        return model

    def data_model(self, model):
        self.add(self.models, "raDataModel", id=model)
        return model

    def option(self, button, action, model, words, target):
        """the entry in iDrive's OPTION panel of the page: opens state target"""
        shown = next(s for s in self.states if s.get("id") == self.page)
        options = shown.find("optionComponents")
        if options is None:
            options = ET.SubElement(shown, "optionComponents")
        self.text_model(model, words)
        self.add(options, "button", id=button, action=action, model=model, text=words)
        self.add(self.actions, "hmiAction", id=action, target=target)

    def state(self, state, parent, title_model, title, event=None, wide=False):
        """a text page; event: a focusEvent, so the plugin hears when it comes into view; wide: the whole width, not
        beside the menu it was opened from (property 24, as NBT Dash's fault detail)"""
        self.text_model(title_model, title)
        node = self.add(self.states, "hmiState", id=state, parentId=parent, textModel=title_model, text=title)
        if event is not None:
            self.add(self.events, "focusEvent", id=event, target=state)
        if wide:
            ET.SubElement(ET.SubElement(node, "properties"), "property", id="24", value="3")
        return self.add_components(node)

    def add_components(self, node):
        return ET.SubElement(node, "components")

    def opens(self, components, button, action, model, words, target):
        """a button that opens another page"""
        self.text_model(model, words)
        self.add(components, "button", id=button, action=action, model=model, text=words)
        self.add(self.actions, "hmiAction", id=action, target=target)

    def press(self, components, button, action, model, words, target=None):
        """a button the plugin hears (raAction); with target, iDrive then opens that page too"""
        self.text_model(model, words)
        self.add(components, "button", id=button, action=action, model=model, text=words)
        if target is None:
            self.add(self.actions, "raAction", id=action)
        else:
            both = self.add(self.add(self.actions, "combinedAction", id=action), "actions")
            self.add(both, "raAction", id=action + 1)
            self.add(both, "hmiAction", id=action + 2, target=target)

    def checkbox(self, components, box, action, tick, model, words):
        self.text_model(model, words)
        self.add(self.models, "raBoolModel", id=tick)
        self.add(self.actions, "raAction", id=action)
        self.add(components, "checkbox", id=box, action=action, model=tick, textModel=model, text=words)

    def line(self, components, label, model, words="", grey=True):
        """a line the plugin fills (or fixed words, when it leaves it alone); the controller passes over it"""
        self.data_model(model)
        node = self.add(components, "label", id=label, model=model, text=words)
        props = ET.SubElement(node, "properties")
        for key in (1, 2) if grey else (2,):
            ET.SubElement(props, "property", id=str(key), value="false")

    def rich_list(self, components, box, model):
        """lines of text the plugin fills (a Richtext list wraps each row over as many lines as it needs)"""
        self.add(self.models, "raListModel", id=model, modelType="Richtext")
        node = self.add(components, "list", id=box, model=model)
        ET.SubElement(ET.SubElement(node, "properties"), "property", id="2", value="false")

    def archive_lines(self):
        """the text archive's lines for these pages: "id=words" """
        return [f"{i}={w}" for i, w in sorted(self.texts.items())]
