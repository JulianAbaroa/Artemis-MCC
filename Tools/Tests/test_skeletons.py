"""
test_skeletons.py
Tests of Data/Skeletons: spartan_reach.json (AN.0: the 82 nodes of the spartan, their parents and roles, and the humanoid map) and humanoid_names.json
(AN.3: the names other tools give to the joints of a body).
"""
import json
import pathlib

NAMES = pathlib.Path(__file__).resolve().parents[2] / "Data" / "Skeletons" / "humanoid_names.json"
SKELETON = pathlib.Path(__file__).resolve().parents[2] / "Data" / "Skeletons" / "spartan_reach.json"


def load():
    return json.loads(SKELETON.read_text(encoding="utf-8"))


def test_nodes_are_in_order_and_each_parent_comes_first():
    nodes = load()["nodes"]
    assert len(nodes) == 82
    assert [node["index"] for node in nodes] == list(range(82))
    assert nodes[0]["parent"] == -1
    assert all(0 <= node["parent"] < node["index"] for node in nodes[1:])
    assert len({node["name"] for node in nodes}) == 82


def test_head_is_node_38_and_the_helmet_hangs_from_it():
    nodes = load()["nodes"]
    assert nodes[38]["name"] == "b_head"
    assert nodes[42]["name"] == "b_helmet" and nodes[42]["parent"] == 38


def test_every_role_is_described():
    skeleton = load()
    assert {node["role"] for node in skeleton["nodes"]} == set(skeleton["roles"])


def test_hands_hang_from_their_forearms():
    nodes = {node["name"]: node for node in load()["nodes"]}
    for side in ("l", "r"):
        hand, forearm, upper = nodes[f"b_{side}_hand"], nodes[f"b_{side}_forearm"], nodes[f"b_{side}_upperarm"]
        assert hand["parent"] == forearm["index"] and forearm["parent"] == upper["index"]


def test_humanoid_slots_name_deforming_nodes():
    skeleton = load()
    roles = {node["name"]: node["role"] for node in skeleton["nodes"]}
    assert len(skeleton["humanoid"]) == 52
    assert all(roles[name] == "deform" for name in skeleton["humanoid"].values())


def test_the_table_of_names_gives_slots_of_the_humanoid_map():
    slots = set(load()["humanoid"])
    conventions = json.loads(NAMES.read_text(encoding="utf-8"))["conventions"]
    assert len({convention["name"] for convention in conventions}) == len(conventions) >= 2
    needed = {"hips", "head"} | {f"{side}_{part}" for side in ("left", "right") for part in ("upper_arm", "lower_arm", "hand", "upper_leg", "lower_leg", "foot")}
    for convention in conventions:
        assert set(convention["joints"].values()) <= slots, convention["name"]
        assert needed <= set(convention["joints"].values()), convention["name"]
