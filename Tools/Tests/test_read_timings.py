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
