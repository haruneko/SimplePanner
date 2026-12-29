"""gen_layout.py のテスト。使い方: python3 ui/test_gen_layout.py"""
import json
import re
import unittest
from pathlib import Path

import gen_layout

REPO = Path(__file__).resolve().parent.parent
MOCK = (REPO / "ui/mock.html").read_text(encoding="utf-8")


def layout():
    return gen_layout.read_layout(MOCK)


def views(uidesc):
    return json.loads(uidesc)["vstgui-ui-description"]["templates"]["view"]


def numbers(text):
    return [float(v) for v in text.split(",")]


class GenLayoutTest(unittest.TestCase):
    def test_committed_files_are_up_to_date(self):
        for path, text in gen_layout.generate(MOCK).items():
            self.assertEqual((REPO / path).read_text(encoding="utf-8"), text, path)

    def test_colors_come_from_mock(self):
        before = gen_layout.make_header(layout())
        self.assertIn("body{0xd8, 0xd0, 0xc0}", before)
        after = gen_layout.make_header(gen_layout.read_layout(MOCK.replace("#d8d0c0", "#123aBC")))
        self.assertIn("body{0x12, 0x3a, 0xbc}", after)
        self.assertEqual(len(re.findall(r"constexpr Color \w+\{", after)), len(layout()["colors"]))

    def test_header_has_every_item(self):
        header = gen_layout.make_header(layout())
        self.assertIn("namespace spn::gui::layout {", header)
        self.assertIn("kWidth = 600;", header)
        self.assertIn("kHeight = 368;", header)
        self.assertIn("kLowerY = 334;", header)
        self.assertIn('{58, 136, 40, "L", "INPUT"}', header)
        self.assertIn('{100, 104, 88, 64, 64, "Gain"}', header)
        self.assertIn('{201, 198, 248, 240, 24, 24, "Pan"}', header)
        for item in layout()["items"]:
            for key in ("label", "letter", "text"):
                if key in item:
                    self.assertIn(f'"{item[key]}"', header)

    def test_header_has_the_entry_over_each_value(self):
        # mock.html の entryRect と同じ場所
        header = gen_layout.make_header(layout())
        self.assertIn("kEntryTextSize = 12;", header)
        for line in ("{100, 98, 169, 76, 18}", "{101, 280, 169, 76, 18}", "{102, 462, 169, 76, 18}",
                     "{200, 98, 299, 76, 18}", "{201, 280, 299, 76, 18}", "{202, 462, 299, 76, 18}"):
            self.assertIn(line, header)

    def test_uidesc_has_one_view_per_control(self):
        uidesc = gen_layout.make_uidesc(layout())
        view = views(uidesc)
        self.assertEqual(numbers(view["attributes"]["size"]), [600, 368])
        children = [c["attributes"] for c in view["children"].values()]
        self.assertEqual(children[0]["custom-view-name"], "background")
        tags = json.loads(uidesc)["vstgui-ui-description"]["control-tags"]
        got = {int(tags[c["control-tag"]]): c["custom-view-name"] for c in children[1:]}
        want = {i["param"]: i["type"] for i in layout()["items"] if "param" in i}
        self.assertEqual(got, want)
        self.assertEqual(sorted(got), [100, 101, 102, 200, 201, 202])

    def test_view_areas_reach_the_value(self):
        # mock.html の area と同じ範囲
        children = views(gen_layout.make_uidesc(layout()))["children"]
        def area(name):
            a = children[name]["attributes"]
            return numbers(a["origin"]) + numbers(a["size"])
        self.assertEqual(area("knob.100"), [96, 88, 80, 99])
        self.assertEqual(area("pan.101"), [190, 94, 256, 93])
        self.assertEqual(area("knob.202"), [460, 218, 80, 99])

    def test_view_areas_contain_the_control_and_do_not_overlap(self):
        items = {i["param"]: i for i in layout()["items"] if "param" in i}
        areas = {}
        uidesc = json.loads(gen_layout.make_uidesc(layout()))["vstgui-ui-description"]
        for child in uidesc["templates"]["view"]["children"].values():
            a = child["attributes"]
            if "control-tag" not in a:
                continue
            x, y = numbers(a["origin"])
            w, h = numbers(a["size"])
            i = items[int(uidesc["control-tags"][a["control-tag"]])]
            self.assertTrue(x <= i["x"] and y <= i["y"], i)
            self.assertTrue(x + w >= i["x"] + i["w"] and y + h >= i["y"] + i["h"], i)
            areas[i["param"]] = (x, y, x + w, y + h)
        for a in areas:
            for b in areas:
                if a < b:
                    p, q = areas[a], areas[b]
                    self.assertFalse(p[0] < q[2] and q[0] < p[2] and p[1] < q[3] and q[1] < p[3], (a, b))

    def test_mistakes_are_errors(self):
        def broken(change):
            data = layout()
            change(data)
            return data

        knob = next(n for n, i in enumerate(layout()["items"]) if i["type"] == "knob")
        for change in (
            lambda d: d["items"][knob].pop("label"),
            lambda d: d["items"][knob].update(lable="x"),
            lambda d: d["items"][knob].update(type="dial"),
            lambda d: d["items"][knob].update(x="44"),
            lambda d: d["items"].append(dict(d["items"][knob])),
            lambda d: d["colors"].update(body="red"),
            lambda d: d.pop("width"),
            lambda d: d.pop("entry"),
            lambda d: d["entry"].pop("size"),
            lambda d: d["entry"].update(w="76"),
        ):
            with self.assertRaises(gen_layout.LayoutError):
                gen_layout.check(broken(change))
        with self.assertRaises(gen_layout.LayoutError):
            gen_layout.read_layout("<html></html>")

    def test_strings_are_escaped(self):
        self.assertEqual(gen_layout.literal('a"b\\\u00b1'), '"a\\"b\\\\\u00b1"')


if __name__ == "__main__":
    unittest.main()
