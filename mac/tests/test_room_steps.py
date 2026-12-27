import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from room_steps import (  # noqa: E402
    brush_command,
    colmap_commands,
    count_registered_images,
    pick_largest_model,
    registration_problem,
    undistort_command,
    viewer_command,
)


def option(cmd, name):
    return cmd[cmd.index(name) + 1]


def test_colmap_starts_from_the_known_lens(tmp_path):
    extract, match, _ = colmap_commands("colmap", tmp_path / "images", tmp_path / "work", 1152, 648)
    assert option(extract, "--ImageReader.camera_params") == "845.0,576.0,324.0,0"
    assert option(extract, "--ImageReader.camera_model") == "SIMPLE_RADIAL"
    assert option(extract, "--ImageReader.single_camera") == "1"
    assert option(extract, "--FeatureExtraction.use_gpu") == "0"
    assert option(extract, "--SiftExtraction.max_num_features") == "4096"
    assert option(extract, "--FeatureExtraction.max_image_size") == "1600"
    assert option(extract, "--FeatureExtraction.num_threads") == "4"
    assert option(match, "--FeatureMatching.num_threads") == "4"
    assert option(match, "--SiftMatching.cpu_brute_force_matcher") == "1"
    assert option(match, "--FeatureMatching.use_gpu") == "0"
    assert option(match, "--SequentialMatching.overlap") == "20"
    assert option(match, "--SequentialMatching.quadratic_overlap") == "1"


def test_full_size_lens_guess(tmp_path):
    extract, _, _ = colmap_commands("colmap", tmp_path, tmp_path, 2304, 1296)
    assert option(extract, "--ImageReader.camera_params") == "1690.0,1152.0,648.0,0"


def test_colmap_runs_extract_match_map_in_order(tmp_path):
    work = tmp_path / "work"
    commands = colmap_commands("/opt/homebrew/bin/colmap", tmp_path / "images", work, 1152, 648)
    assert [c[1] for c in commands] == ["feature_extractor", "sequential_matcher", "mapper"]
    assert all(c[0] == "/opt/homebrew/bin/colmap" for c in commands)
    assert option(commands[0], "--database_path") == str(work / "database.db")
    assert option(commands[2], "--output_path") == str(work / "sparse")
    assert all(isinstance(a, str) for c in commands for a in c)


def test_undistort_command(tmp_path):
    cmd = undistort_command("colmap", tmp_path / "images", tmp_path / "sparse/1", tmp_path / "und")
    assert cmd[1] == "image_undistorter"
    assert option(cmd, "--input_path") == str(tmp_path / "sparse/1")
    assert option(cmd, "--output_type") == "COLMAP"


def test_brush_command(tmp_path):
    assert brush_command("brush", tmp_path / "data", tmp_path / "out") == [
        "brush", str(tmp_path / "data"),
        "--total-steps", "15000",
        "--max-resolution", "1152",
        "--export-every", "15000",
        "--export-path", str(tmp_path / "out"),
        "--export-name", "splat.ply",
    ]


def test_viewer_command(tmp_path):
    assert viewer_command("brush", tmp_path / "splat.ply") == ["brush", str(tmp_path / "splat.ply"), "--with-viewer"]


IMAGES_TXT = """# Image list with two lines of data per image:
#   IMAGE_ID, QW, QX, QY, QZ, TX, TY, TZ, CAMERA_ID, NAME
#   POINTS2D[] as (X, Y, POINT3D_ID)
# Number of images: 3, mean observations per image: 2
1 1 0 0 0 0 0 0 1 000001.jpg
10.0 20.0 -1 30.0 40.0 5
2 1 0 0 0 0 0 1 1 000002.jpg

3 1 0 0 0 0 0 2 1 000003.jpg
1.0 2.0 7
"""


def test_count_registered_images():
    assert count_registered_images(IMAGES_TXT) == 3
    assert count_registered_images("# nothing\n") == 0


def test_largest_model_is_chosen():
    assert pick_largest_model({"0": 40, "1": 180, "2": 12}) == "1"


def test_registration_problem():
    message = registration_problem(20, 200)
    assert message is not None and "20 of 200" in message and "light" in message
    assert registration_problem(180, 200) is None
    assert registration_problem(62, 150) is None  # enough to train a room, even if under half
    assert registration_problem(29, 40) is not None


def test_registration_warning():
    from room_steps import registration_warning

    message = registration_warning(62, 150)
    assert message is not None and "62 of 150" in message
    assert registration_warning(140, 150) is None
