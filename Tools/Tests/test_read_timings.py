"""
test_read_timings.py
Tests of Tools/read_timings.py: the lines of the log it reads (the GPU of the two passes of the ghosts, the instanced groups by level of the own LOD and the
instanced draws simplified) and the steps it prints.
"""
import read_timings

GPU_PASS = "{0} ms 100 vertices 50 triangles 10 vs 20 ps"
GPU_LINE = ("[EntryInjectionService] INFO: GPU of the ghosts per frame over 4 frames (1 discarded): frame 16.50 ms, albedo " + GPU_PASS.format("2.000")
            + ", color " + GPU_PASS.format("3.000") + ".")
GROUPS_LINE = ("[EntryInjectionService] INFO: Instanced ghosts in this window: 12 groups drawn as one (G0 3, G1 4, G2 5, G3 0, G4 1, G5 2, G6 6) with 90 objects, "
               "2 objects drawn one by one; 5 draws.")
CPU_PREFIX = ("[EntryInjectionService] INFO: Timings per frame over 4 frames: frame 16.00 ms, 100 ghosts with 120 objects built and 3 far parts left out, 2 far objects reused, "
              "datums 1.00 ms, engine preparation 2.00 ms, draw 3.00 ms in 50 model renders")
LOD_LINE = ("[EntryInjectionService] INFO: Own LOD of the ghosts in this window: draws asked at level 0 1, 1 2, 2 3, 3 4, 4 0, 5 0, 6 1; drawn simplified at level "
            "1 1, 2 2, 3 3, 4 0, 5 0, 6 1; instanced draws drawn simplified at level 1 5, 2 6, 3 7, 4 8, 5 9, 6 10; 4 meshes kept, 0 not simplified.")
OLD_LOD_LINE = ("[EntryInjectionService] INFO: Own LOD of the ghosts in this window: draws asked at level 0 1, 1 2, 2 3, 3 4; drawn simplified at level "
                "1 1, 2 2, 3 3; instanced draws drawn simplified at level 1 5, 2 6, 3 7; 4 meshes kept, 0 not simplified.")


def test_gpu_line_has_only_albedo_and_color():
    match = read_timings.GPU.search(GPU_LINE)
    assert match is not None
    assert float(match["albedo"]) == 2.0 and float(match["color"]) == 3.0
    assert read_timings.PASSES == ("albedo", "color")


def test_cpu_line_reads_the_engine_calls_and_the_palettes_from_nodes_and_the_old_line_too():
    new = read_timings.CPU.search(CPU_PREFIX + ", 130 objects prepared by the engine, 3900 palettes built from nodes in 1.25 ms, ghosts from the camera nearest 1.0 median 2.0 farthest 3.0 wu.")
    assert new is not None
    assert int(new["calls"]) == 130 and float(new["nodes"]) == 3900 and float(new["nodems"]) == 1.25 and float(new["median"]) == 2.0
    old = read_timings.CPU.search(CPU_PREFIX + ", ghosts from the camera nearest 1.0 median 2.0 farthest 3.0 wu.")
    assert old is not None and old["calls"] is None and float(old["farthest"]) == 3.0
    assert read_timings.weighted([old.groupdict()], read_timings.CPU_FIELDS)["nodems"] == 0


def test_instanced_groups_and_draws_by_level_whatever_the_count_of_levels():
    groups = read_timings.GROUPS.search(GROUPS_LINE)
    assert groups is not None and read_timings.levels(groups["levels"]) == {0: 3, 1: 4, 2: 5, 3: 0, 4: 1, 5: 2, 6: 6}
    draws = read_timings.LOD_DRAWS.search(LOD_LINE)
    assert draws is not None and read_timings.levels(draws["levels"]) == {1: 5, 2: 6, 3: 7, 4: 8, 5: 9, 6: 10}
    old = read_timings.LOD_DRAWS.search(OLD_LOD_LINE)
    assert old is not None and read_timings.levels(old["levels"]) == {1: 5, 2: 6, 3: 7}
    assert read_timings.average_levels([{1: 4, 2: 2}, {1: 2, 3: 6}]) == {1: 3.0, 2: 1.0, 3: 3.0}


def test_log_without_the_old_lod_sample_still_reads(tmp_path):
    log = tmp_path / "Artemis.txt"
    lines = [
        "2026-12-16 10:00:00 [Theater] INFO: Measurement started: label 'a', ghost counts 8, 1 runs, copy spacing 1.0 wu",
        "2026-12-16 10:00:01 [Theater] INFO: Measurement step 1 of 1 measured from here: 8 ghosts made, label 'a'",
        "2026-12-16 10:00:02 " + GROUPS_LINE,
        "2026-12-16 10:00:02 " + LOD_LINE,
        "2026-12-16 10:00:02 " + GPU_LINE,
    ]
    log.write_text("\n".join(lines) + "\n", encoding="utf-8")
    measured, _ = read_timings.read_log(str(log))
    assert len(measured) == 1
    assert len(measured[0].groups) == 1 and len(measured[0].lod_draws) == 1 and len(measured[0].gpu) == 1


def test_cpu_line_reads_the_present_times_and_the_frame_is_split(tmp_path, capsys):
    tail = ", 130 objects prepared by the engine, 3900 palettes built from nodes in 1.25 ms, ghosts from the camera nearest 1.0 median 2.0 farthest 3.0 wu"
    line = read_timings.CPU.search(CPU_PREFIX + tail + ", Present 4.50 ms, Artemis at Present 0.75 ms.")
    assert line is not None and float(line["present"]) == 4.5 and float(line["artemis"]) == 0.75
    assert read_timings.CPU.search(CPU_PREFIX + tail + ".")["present"] is None

    step = read_timings.Step(ghosts=100, first_time="10:00:00", label="a", step="1/1", cpu=[line.groupdict()])
    read_timings.print_split(step)
    old = read_timings.Step(ghosts=100, first_time="10:00:00", label="b", step="1/1", cpu=[read_timings.CPU.search(CPU_PREFIX + tail + ".").groupdict()])
    read_timings.print_split(old)
    printed = capsys.readouterr().out
    # 16 ms = ghosts 1 + 2 + 3 + 1.25 = 7.25, Present 4.5, Artemis 0.75, game 3.5.
    assert "Frame of a 1/1: 16.0 ms = ghosts 7.2 + Present 4.5 + Artemis at Present 0.8 + game 3.5." in printed
    assert "Frame of b 1/1: 16.0 ms = ghosts 7.2 + rest 8.8 (game, Present and Artemis at Present together)." in printed


def test_the_makes_of_the_theater_are_read_into_their_step(tmp_path, capsys):
    tail = ", 130 objects prepared by the engine, 3900 palettes built from nodes in 1.25 ms, ghosts from the camera nearest 1.0 median 2.0 farthest 3.0 wu"
    log = tmp_path / "Artemis.txt"
    log.write_text("\n".join([
        "2026-12-17 10:00:00 [TheaterService] INFO: Measurement started: label 'm', ghost counts 100, 32 runs, copy spacing 0.50 wu, settle 3.0 s, hold 8.0 s.",
        "2026-12-17 10:00:03 [TheaterService] INFO: Measurement step 1 of 1 measured from here: 100 ghosts made, label 'm'.",
        "2026-12-17 10:00:04 " + CPU_PREFIX + tail + ", Present 4.50 ms, Artemis at Present 0.75 ms.",
        "2026-12-17 10:00:11 [TheaterService] INFO: Measurement step 1 of 1: the theater made the ghosts 30 times in 60 frames, 1.20 ms each.",
        "2026-12-17 10:00:11 [TheaterService] INFO: Measurement step 1 of 1 ends.",
    ]) + "\n", encoding="utf-8")

    measured, _ = read_timings.read_log(str(log))
    assert len(measured) == 1 and measured[0].makes == {"makes": 30.0, "frames": 60.0, "make": 1.2, "apart": False}
    read_timings.print_split(measured[0])
    printed = capsys.readouterr().out
    # 30 makes of 1.2 ms over 60 frames are 0.6 ms per frame.
    assert "Artemis at Present 0.8 (the theater made the ghosts in 0.6 ms of it, 1.20 ms each in 30 of 60 frames) + game 3.5." in printed

    # A maker on a thread of its own is shown after the frame, not inside Artemis at Present.
    apart = read_timings.MAKES.search("Measurement step 1 of 1: the theater made the ghosts 30 times in 60 frames, 1.20 ms each, on a thread of its own.")
    measured[0].makes = {name: float(apart[name]) for name in ("makes", "frames", "make")} | {"apart": apart["apart"] is not None}
    read_timings.print_split(measured[0])
    printed = capsys.readouterr().out
    assert "Artemis at Present 0.8 + game 3.5. The theater made the ghosts on a thread of its own, 1.20 ms each in 30 of 60 frames." in printed


def test_cpu_line_reads_the_objects_out_of_view_and_the_line_without_them():
    new = read_timings.CPU.search(CPU_PREFIX.replace("2 far objects reused, ", "2 far objects reused, 700 out of view left unbuilt, ") + ".")
    assert new is not None and float(new["unseen"]) == 700 and float(new["datums"]) == 1.0
    old = read_timings.CPU.search(CPU_PREFIX + ".")
    assert old is not None and old["unseen"] is None
    assert read_timings.weighted([old.groupdict()], read_timings.CPU_FIELDS)["unseen"] == 0
    hidden = read_timings.CPU.search(CPU_PREFIX.replace("2 far objects reused, ", "2 far objects reused, 700 out of view left unbuilt, 300 behind the depth, ") + ".")
    assert hidden is not None and float(hidden["occluded"]) == 300 and float(hidden["unseen"]) == 700


PARTS_LINE = ("[EntryInjectionService] INFO: Ghost parts in this window over 10 frames: 3 parts, 409.5 objects drawn per frame; per definition and pass: "
              "000000AB albedo 2 parts, 2 materials, 300.0 objects per frame, 6000 triangles per frame; 000000AB color 1 parts, 1 materials, 109.5 objects per frame, 900 triangles per frame.")


def part_line(start, objects, triangles, levels, material=0, scale="0.250", rows=4):
    return (f"[EntryInjectionService] INFO: Ghost part: definition 000000AB albedo draw {start}/30/5 material {material} scale {scale} rows {rows}: {objects} objects per frame, "
            f"{triangles} triangles per object, levels {levels}.")


def test_part_lines_are_read_and_averaged_over_the_windows_of_a_step(tmp_path, capsys):
    log = tmp_path / "Artemis.txt"
    lines = [
        "2026-12-17 10:00:00 [Theater] INFO: Measurement started: label 'a', ghost counts 8, 1 runs, copy spacing 1.0 wu",
        "2026-12-17 10:00:01 [Theater] INFO: Measurement step 1 of 1 measured from here: 8 ghosts made, label 'a'",
        "2026-12-17 10:00:02 " + PARTS_LINE,
        "2026-12-17 10:00:02 " + part_line(10, "200.0", "20", "L0 50.0, L2 150.0"),
        "2026-12-17 10:00:02 " + part_line(40, "100.0", "10", "L1 100.0", material=1, scale="0.000"),
        "2026-12-17 10:00:03 " + PARTS_LINE,
        "2026-12-17 10:00:03 " + part_line(10, "100.0", "20", "L0 100.0", rows=6),
    ]
    log.write_text("\n".join(lines) + "\n", encoding="utf-8")
    measured, _ = read_timings.read_log(str(log))
    assert len(measured) == 1 and len(measured[0].part_windows) == 2
    assert [len(window["lines"]) for window in measured[0].part_windows] == [2, 1]
    assert measured[0].part_windows[0]["frames"] == 10 and measured[0].part_windows[0]["groups"].startswith("000000AB albedo 2 parts")

    rows = read_timings.average_parts(measured[0].part_windows)
    assert [row["key"][2] for row in rows] == [10, 40]
    first = rows[0]
    assert first["objects"] == 150.0 and first["triangles"] == 20.0 and first["rows"] == 6 and first["scale"] == 0.25
    assert first["levels"] == {0: 75.0, 2: 75.0}
    assert rows[1]["objects"] == 50.0 and rows[1]["levels"] == {1: 50.0}

    read_timings.print_parts(measured[0], 40)
    printed = capsys.readouterr().out
    assert "Parts of a 1/1 (last window of 2, 10 frames): 3 parts, 409.5 objects drawn per frame; per definition and pass: 000000AB albedo 2 parts" in printed
    assert "Top 40 parts of a 1/1 averaged over 2 windows" in printed
    assert "10/30/5   0   0.250    6         150.0         20  L0 75.0, L2 75.0" in printed
    read_timings.print_parts(measured[0], 0)
    assert capsys.readouterr().out == ""


BOXES_LINE = ("[EntryInjectionService] INFO: Ghost part boxes in this window: {with_} parts with box, 3 without box (layout is not known x 2; layout has other formats x 1), "
              "20 checked with 60 objects, {vertices} vertices checked, {outside} outside (beyond 0.0001 wu), worst distance outside {worst} wu, mean slack {slack} (volume of the "
              "skinned vertices over the volume of the box){notes}.")


def test_the_check_of_the_boxes_is_read_and_summed_over_the_windows_of_a_step(tmp_path, capsys):
    log = tmp_path / "Artemis.txt"
    lines = [
        "2026-12-17 10:00:00 [Theater] INFO: Measurement started: label 'a', ghost counts 8, 1 runs, copy spacing 1.0 wu",
        "2026-12-17 10:00:01 [Theater] INFO: Measurement step 1 of 1 measured from here: 8 ghosts made, label 'a'",
        "2026-12-17 10:00:02 " + BOXES_LINE.format(with_=20, vertices=1000, outside=0, worst="0.000000", slack="0.250", notes=""),
        "2026-12-17 10:00:03 " + BOXES_LINE.format(with_=21, vertices=3000, outside=2, worst="0.000030", slack="0.750", notes="; 2 parts with the vertices not kept (over the cap)"),
    ]
    log.write_text("\n".join(lines) + "\n", encoding="utf-8")
    measured, _ = read_timings.read_log(str(log))
    assert len(measured) == 1 and len(measured[0].box_windows) == 2
    first, second = measured[0].box_windows
    assert first["with"] == 20 and first["without"] == 3 and first["reasons"].startswith("layout is not known x 2") and first["vertices"] == 1000 and first["slack"] == 0.25
    assert first["notes"] == "" and second["outside"] == 2 and second["worst"] == 0.00003 and second["notes"].startswith("2 parts with the vertices not kept")

    read_timings.print_boxes(measured[0])
    printed = capsys.readouterr().out
    assert "Part boxes of a 1/1 (2 windows): last window 21 parts with box, 3 without (layout is not known x 2; layout has other formats x 1); 4000 vertices checked in the step, 2 outside" in printed
    assert "worst distance outside 0.000030 wu, mean slack 0.500" in printed
    assert "last window: 2 parts with the vertices not kept" in printed


CULLING_LINE = ("[EntryInjectionService] INFO: GPU culling of ghost parts in this window: {tested} members tested in 50 dispatches read back (1 not read), 100 with no box, {outside} out of the view, "
                "{behind} behind the depth, {visible} visible; 60 frames, 120.0 jobs per frame of which 100.5 with a box, 5000 batches drawn indirect (3 with the arguments written again by the cpu); "
                "gpu {gpu} ms per frame over 55 frames (inside the albedo pass), cpu {cpu} ms per frame (inside the cpu of the instanced ghosts).")


def test_the_culling_of_the_parts_is_read_and_summed_over_the_windows_of_a_step(tmp_path, capsys):
    log = tmp_path / "Artemis.txt"
    lines = [
        "2026-12-17 10:00:00 [Theater] INFO: Measurement started: label 'a', ghost counts 8, 1 runs, copy spacing 1.0 wu",
        "2026-12-17 10:00:01 [Theater] INFO: Measurement step 1 of 1 measured from here: 8 ghosts made, label 'a'",
        "2026-12-17 10:00:02 " + CULLING_LINE.format(tested=1000, outside=300, behind=100, visible=600, gpu="0.100", cpu="0.200"),
        "2026-12-17 10:00:03 " + CULLING_LINE.format(tested=1000, outside=100, behind=100, visible=800, gpu="0.300", cpu="0.400"),
    ]
    log.write_text("\n".join(lines) + "\n", encoding="utf-8")
    measured, _ = read_timings.read_log(str(log))
    assert len(measured) == 1 and len(measured[0].cull_windows) == 2
    first = measured[0].cull_windows[0]
    assert first["tested"] == 1000 and first["outside"] == 300 and first["gpu"] == 0.1 and first["boxed"] == 100.5 and first["patched"] == 3

    read_timings.print_culling(measured[0])
    printed = capsys.readouterr().out
    assert "GPU culling of a 1/1 (2 windows): 2000 members tested, no box 10.0%, out of the view 20.0%, behind the depth 10.0%, visible 70.0%" in printed
    assert "10000 batches drawn indirect (6 patched by the cpu)" in printed
    assert "0.200 ms on the gpu" in printed and "0.300 ms on the cpu" in printed
    assert "gpu split" not in printed and first["test"] is None


def test_the_split_of_the_culling_on_the_gpu_is_read_when_the_line_has_it(tmp_path, capsys):
    log = tmp_path / "Artemis.txt"
    split = CULLING_LINE.replace("(inside the albedo pass)", "(inside the albedo pass: test {test}, compact {compact}, rows after it {rows})")
    lines = [
        "2026-12-18 10:00:00 [Theater] INFO: Measurement started: label 'a', ghost counts 8, 1 runs, copy spacing 1.0 wu",
        "2026-12-18 10:00:01 [Theater] INFO: Measurement step 1 of 1 measured from here: 8 ghosts made, label 'a'",
        "2026-12-18 10:00:02 " + split.format(tested=1000, outside=300, behind=100, visible=600, gpu="1.000", cpu="0.200", test="0.400", compact="0.600", rows="2.000"),
        "2026-12-18 10:00:03 " + split.format(tested=1000, outside=100, behind=100, visible=800, gpu="3.000", cpu="0.400", test="0.600", compact="2.400", rows="4.000"),
    ]
    log.write_text("\n".join(lines) + "\n", encoding="utf-8")
    measured, _ = read_timings.read_log(str(log))
    assert len(measured) == 1 and len(measured[0].cull_windows) == 2
    first = measured[0].cull_windows[0]
    assert first["test"] == 0.4 and first["compact"] == 0.6 and first["rows"] == 2.0 and first["cpu"] == 0.2

    read_timings.print_culling(measured[0])
    printed = capsys.readouterr().out
    assert "gpu split (2 windows): test 0.500 ms, compact 1.500 ms, rows after it 3.000 ms per frame." in printed


def test_the_line_of_the_boxes_with_no_slack_is_read():
    match = read_timings.BOXES.search(BOXES_LINE.format(with_=1, vertices=0, outside=0, worst="0.000000", slack="none", notes="").replace("mean slack none (volume of the skinned vertices "
                                      "over the volume of the box)", "mean slack none"))
    assert match is not None and match["slack"] is None and match["with"] == "1"


def test_the_summary_of_a_window_with_dropped_parts_is_read():
    match = read_timings.PARTS.search("Ghost parts in this window over 4 frames: 1024 parts, 10.0 objects drawn per frame, 5 draws with 10 objects beyond the 1024 parts kept are not counted; "
                                      "per definition and pass: 00000001 color 1024 parts, 3 materials, 10.0 objects per frame, 20 triangles per frame.")
    assert match is not None and match["dropped"].startswith(", 5 draws") and match["groups"].startswith("00000001 color")


def test_the_preparation_of_the_rows_is_read_from_the_line_of_the_gpu_and_weighted_by_its_frames(tmp_path, capsys):
    log = tmp_path / "Artemis.txt"
    prepare = GPU_LINE[:-1] + "; prepare over {frames} frames (palettes copied to video memory): palette copy {copy} ms, rows {rows} ms."
    lines = [
        "2026-12-18 10:00:00 [Theater] INFO: Measurement started: label 'a', ghost counts 8, 1 runs, copy spacing 1.0 wu",
        "2026-12-18 10:00:01 [Theater] INFO: Measurement step 1 of 1 measured from here: 8 ghosts made, label 'a'",
        "2026-12-18 10:00:02 " + prepare.format(frames=1, copy="0.100", rows="2.000"),
        "2026-12-18 10:00:03 " + prepare.format(frames=3, copy="0.500", rows="6.000"),
        "2026-12-18 10:00:04 " + GPU_LINE,
    ]
    log.write_text("\n".join(lines) + "\n", encoding="utf-8")
    measured, _ = read_timings.read_log(str(log))
    assert len(measured) == 1 and len(measured[0].gpu) == 3
    first, old = measured[0].gpu[0], measured[0].gpu[2]
    assert first["albedo"] == "2.000" and first["prepframes"] == "1" and first["copy"] == "0.100" and old["prepframes"] is None

    read_timings.print_prepare(measured[0], "a 1/1")
    printed = capsys.readouterr().out
    assert "Preparation of a 1/1 inside the albedo pass (4 frames, palettes copied to video memory): palette copy 0.400 ms, rows 5.000 ms per frame." in printed

def test_the_build_of_the_palettes_from_the_nodes_is_read_and_weighted_by_the_frames_of_each_window(tmp_path, capsys):
    log = tmp_path / "Artemis.txt"
    plain = GPU_LINE[:-1] + "; prepare over {frames} frames (palettes copied to video memory): palette copy {copy} ms, rows {rows} ms."
    skinned = GPU_LINE[:-1] + "; prepare over {frames} frames (palettes copied to video memory): palette copy {copy} ms, skin {skin} ms over {skinframes} frames, rows {rows} ms."
    lines = [
        "2026-12-18 10:00:00 [Theater] INFO: Measurement started: label 'a', ghost counts 8, 1 runs, copy spacing 1.0 wu",
        "2026-12-18 10:00:01 [Theater] INFO: Measurement step 1 of 1 measured from here: 8 ghosts made, label 'a'",
        "2026-12-18 10:00:02 " + skinned.format(frames=3, copy="0.100", skin="0.400", skinframes=3, rows="2.000"),
        "2026-12-18 10:00:03 " + plain.format(frames=1, copy="0.500", rows="6.000"),
    ]
    log.write_text("\n".join(lines) + "\n", encoding="utf-8")
    measured, _ = read_timings.read_log(str(log))
    assert len(measured) == 1 and len(measured[0].gpu) == 2
    first, second = measured[0].gpu
    assert first["skin"] == "0.400" and first["skinframes"] == "3" and first["rows"] == "2.000" and second["skin"] is None

    read_timings.print_prepare(measured[0], "a 1/1")
    printed = capsys.readouterr().out
    assert "palette copy 0.200 ms, palettes built from nodes 0.300 ms (3 frames), rows 3.000 ms per frame." in printed