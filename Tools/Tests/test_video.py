"""
test_video.py
Tests of Tools/video.py: the size and the length of the file, and the images a recorder repeated.
"""
import shutil, subprocess

import pytest

import video

needs_ffmpeg = pytest.mark.skipif(not (shutil.which("ffmpeg") and shutil.which("ffprobe")), reason="ffmpeg is not installed")


def record(path, image, seconds, rate):
    """A recording of rate images per second of a picture that moves."""
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-f", "lavfi", "-i", image, "-t", str(seconds), "-r", str(rate), "-c:v", "libx264", "-crf", "10", "-preset", "ultrafast", str(path)], check=True)


def test_the_image_has_the_size_without_the_music():
    assert video.image_bitrate(20, 1, 75) == int(19e6 * 8 * video.IMAGE_PART / 75)
    assert video.image_bitrate(20, 1, 90) < video.image_bitrate(20, 1, 75)
    with pytest.raises(video.VideoError):
        video.image_bitrate(1, 1, 75)


def test_a_wrong_recording_is_said(tmp_path):
    with pytest.raises(video.VideoError):
        video.make(str(tmp_path / "none.mkv"), str(tmp_path / "a.mp4"), 0, 0, False, 20, 1, 1080, 60)
    source = tmp_path / "a.mkv"
    source.write_bytes(b"")
    with pytest.raises(video.VideoError):
        video.make(str(source), str(source), 0, 0, False, 20, 1, 1080, 60)
    with pytest.raises(video.VideoError):
        video.make(str(source), str(tmp_path / "a.mp4"), 0, 0, True, 20, 1, 1080, 60)


@needs_ffmpeg
def test_a_noisy_recording_fits_and_the_last_image_stays(tmp_path):
    source, output = tmp_path / "a.mkv", tmp_path / "b" / "a.mp4"
    record(source, "testsrc2=s=640x360:r=60,noise=alls=60:allf=t", 3, 60)
    size, length, _ = video.make(str(source), str(output), 0, 4.0, False, 1.5, 0.5, 240, 30)
    assert size == output.stat().st_size and 300_000 < size <= 1_000_000
    assert length == pytest.approx(4.0, abs=0.05)


@needs_ffmpeg
def test_one_by_one_every_image_of_the_game_is_one_of_the_video(tmp_path):
    # A game at 20 images per second recorded at 60: each one three times.
    source, output = tmp_path / "a.mkv", tmp_path / "a.mp4"
    record(source, "testsrc2=s=320x240:r=20,fps=60", 3, 60)
    image = video.image_filter(True, 0, 1080, 60)
    done = subprocess.run(["ffmpeg", "-v", "error", "-i", str(source), "-vf", image, "-f", "framemd5", "-"], capture_output=True, text=True, check=True)
    images = [line for line in done.stdout.splitlines() if line and not line.startswith("#")]
    assert len(images) == pytest.approx(60, abs=2)
    _, length, _ = video.make(str(source), str(output), 0, 1.5, True, 2, 1, 1080, 60)
    assert length == pytest.approx(1.5, abs=0.05)
