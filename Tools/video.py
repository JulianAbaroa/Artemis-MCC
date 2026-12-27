"""
video.py
The file to share of a video recorded from the theater (the button 'Play the video' of its tab), under a size limit. It needs ffmpeg and ffprobe.

    python Tools/video.py recording.mkv
                                          Writes build/videos/recording.mp4, of 20 MB at most with 1 of them left for a music that is put later. The sound of the
                                          recording is not kept.
        --seconds N                       How long the video is: what 'Video length' said in the panel. What is recorded after it is left out, and if it is short the
                                          last image stays. Without it, the whole recording.
        --start N                         Seconds of the recording before the video starts (default 0).
        --one-by-one                      For a film played frame by frame in a game that did not hold its 60 images per second: the images the recorder repeated go away
                                          and the ones left are played at 60 per second, so the speed is the asked one. The wait before the video goes away
                                          with them when nothing moves in it. It needs --seconds, because the still images of the closing go away too and are put back.
        --megabytes N                     The limit of the file, with the music (default 20). A megabyte is 1 000 000 bytes.
        --music-megabytes N               What is left for the music (default 1).
        --height N                        The greatest height of the image (default 1080).
        --fps N                           The images per second of the file (default 60). With 30 each image has twice the size.
        -o PATH                           Other file.

It goes over the video twice, so the size is the one asked, and it is checked: a file that came out larger is made again with less.
Exit code: 0 done, 1 the recording has a problem (printed), 2 ffmpeg is missing or failed.
"""
import argparse, os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUTPUT = os.path.join(ROOT, "build", "videos")

# The images per second of a film frame by frame (k_VideoRate of the theater).
VIDEO_RATE = 60
# The part of the size for the image: the rest is what the file says of itself.
IMAGE_PART = 0.97
ATTEMPTS = 3


class VideoError(Exception):
    pass


class ToolError(Exception):
    pass


def image_bitrate(megabytes, music_megabytes, seconds):
    """The bits per second the image may have for the file and its music to fit."""
    room = megabytes - music_megabytes
    if room <= 0 or seconds <= 0:
        raise VideoError("there is no room for the image: check --megabytes, --music-megabytes and --seconds")
    return int(room * 1_000_000 * 8 * IMAGE_PART / seconds)


def image_filter(one_by_one, seconds, height, fps):
    steps = []
    if one_by_one:
        steps += ["mpdecimate", f"setpts=N/{VIDEO_RATE}/TB"]
    steps += [f"fps={fps}", f"scale=-2:'trunc(min({height},ih)/2)*2'"]
    if seconds:
        # The last image stays until the end is reached.
        steps.append("tpad=stop=-1:stop_mode=clone")
    return ",".join(steps + ["format=yuv420p"])


def pass_command(source, output, number, log, bitrate, image, start, seconds):
    command = ["ffmpeg", "-y", "-v", "error", "-ss", str(start), "-i", source, "-map", "0:v:0", "-vf", image]
    if seconds:
        command += ["-t", str(seconds)]
    command += ["-c:v", "libx264", "-preset", "slow", "-b:v", str(bitrate), "-maxrate", str(bitrate * 2), "-bufsize", str(bitrate * 4), "-pass", str(number), "-passlogfile", log]
    return command + (["-f", "null", os.devnull] if number == 1 else ["-movflags", "+faststart", output])


def run(command):
    try:
        done = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace")
    except OSError as error:
        raise ToolError(f"{command[0]} cannot be run: {error}")
    if done.returncode != 0:
        raise ToolError(f"{command[0]} failed: {done.stderr.strip()[-600:]}")
    return done.stdout


def length_of(path):
    text = run(["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "default=nw=1:nk=1", path]).strip()
    try:
        return float(text)
    except ValueError:
        raise VideoError(f"{path} does not say how long it is")


def make(source, output, start, seconds, one_by_one, megabytes, music_megabytes, height, fps):
    if not os.path.isfile(source):
        raise VideoError(f"there is no {source}")
    if os.path.abspath(source) == os.path.abspath(output):
        raise VideoError("the output is the recording itself")
    if one_by_one and not seconds:
        raise VideoError("--one-by-one needs --seconds")

    length = seconds or length_of(source) - start
    bitrate = image_bitrate(megabytes, music_megabytes, length)
    room = (megabytes - music_megabytes) * 1_000_000
    image = image_filter(one_by_one, seconds, height, fps)
    os.makedirs(os.path.dirname(os.path.abspath(output)), exist_ok=True)

    with tempfile.TemporaryDirectory() as folder:
        log = os.path.join(folder, "pass")
        for _ in range(ATTEMPTS):
            for number in (1, 2):
                run(pass_command(source, output, number, log, bitrate, image, start, seconds))
            size = os.path.getsize(output)
            if size <= room:
                return size, length_of(output), bitrate
            bitrate = int(bitrate * room / size * IMAGE_PART)
    raise VideoError(f"{output} is still of {size / 1e6:.1f} MB after {ATTEMPTS} attempts")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("recording")
    parser.add_argument("--seconds", type=float, default=0.0)
    parser.add_argument("--start", type=float, default=0.0)
    parser.add_argument("--one-by-one", action="store_true")
    parser.add_argument("--megabytes", type=float, default=20.0)
    parser.add_argument("--music-megabytes", type=float, default=1.0)
    parser.add_argument("--height", type=int, default=1080)
    parser.add_argument("--fps", type=int, default=VIDEO_RATE)
    parser.add_argument("-o", "--output")
    arguments = parser.parse_args()
    output = arguments.output or os.path.join(OUTPUT, os.path.splitext(os.path.basename(arguments.recording))[0] + ".mp4")

    try:
        size, length, bitrate = make(arguments.recording, output, arguments.start, arguments.seconds, arguments.one_by_one, arguments.megabytes, arguments.music_megabytes,
                                     arguments.height, arguments.fps)
    except VideoError as error:
        print(error)
        return 1
    except ToolError as error:
        print(error)
        return 2
    print(f"{output}: {length:.2f} s, {size / 1e6:.2f} MB, {bitrate / 1000:.0f} kbit/s of image")
    return 0


if __name__ == "__main__":
    sys.exit(main())
