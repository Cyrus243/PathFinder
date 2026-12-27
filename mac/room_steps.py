"""The COLMAP and Brush command lines for the 3D room, and reading their results."""

from __future__ import annotations

from pathlib import Path

# Camera Module 3, 2304x1296 binned mode: 4.74 mm lens / (1.4 um pixels x 2).
FOCAL_PX_AT_2304 = 1690
FULL_WIDTH = 2304


def colmap_commands(colmap: str, images: Path, work: Path, width: int, height: int) -> list[list[str]]:
    focal = FOCAL_PX_AT_2304 * width / FULL_WIDTH
    database = str(work / "database.db")
    return [
        [colmap, "feature_extractor",
         "--database_path", database,
         "--image_path", str(images),
         "--ImageReader.single_camera", "1",
         "--ImageReader.camera_model", "SIMPLE_RADIAL",
         "--ImageReader.camera_params", f"{focal:.1f},{width / 2:.1f},{height / 2:.1f},0",
         "--FeatureExtraction.use_gpu", "0",
         "--SiftExtraction.max_num_features", "4096",
         # Full-size SIFT on 8 threads swaps an 8 GB Mac to a crawl.
         "--FeatureExtraction.max_image_size", "1600",
         "--FeatureExtraction.num_threads", "4"],
        [colmap, "sequential_matcher",
         "--database_path", database,
         "--FeatureMatching.use_gpu", "0",
         "--FeatureMatching.num_threads", "4",
         # Homebrew's faiss 1.16 crashes COLMAP 4.2.1's default CPU matcher.
         "--SiftMatching.cpu_brute_force_matcher", "1",
         "--SequentialMatching.overlap", "20",
         "--SequentialMatching.quadratic_overlap", "1"],
        [colmap, "mapper",
         "--database_path", database,
         "--image_path", str(images),
         "--output_path", str(work / "sparse")],
    ]


def undistort_command(colmap: str, images: Path, model: Path, out: Path) -> list[str]:
    return [colmap, "image_undistorter",
            "--image_path", str(images),
            "--input_path", str(model),
            "--output_path", str(out),
            "--output_type", "COLMAP"]


def model_to_text_command(colmap: str, model: Path, out: Path) -> list[str]:
    return [colmap, "model_converter",
            "--input_path", str(model),
            "--output_path", str(out),
            "--output_type", "TXT"]


def brush_command(brush: str, dataset: Path, out: Path, steps: int = 15000,
                  max_resolution: int = 1152) -> list[str]:
    return [brush, str(dataset),
            "--total-steps", str(steps),
            "--max-resolution", str(max_resolution),
            "--export-every", str(steps),
            "--export-path", str(out),
            "--export-name", "splat.ply"]


def viewer_command(brush: str, splat: Path) -> list[str]:
    return [brush, str(splat), "--with-viewer"]


def count_registered_images(images_txt: str) -> int:
    lines = [line for line in images_txt.splitlines() if not line.startswith("#")]
    return (len(lines) + 1) // 2


def pick_largest_model(counts: dict[str, int]) -> str:
    return max(counts, key=lambda name: counts[name])


RECORD_BETTER = "Record again with more light, for longer, driving in curves without spinning."


def registration_problem(registered: int, total: int) -> str | None:
    """Too few frames placed to train a room at all."""
    if registered < 30:
        return f"COLMAP placed only {registered} of {total} frames. {RECORD_BETTER}"
    return None


def registration_warning(registered: int, total: int) -> str | None:
    """Enough to train, but the room will only cover part of the drive."""
    if registered < 0.5 * total:
        return (f"COLMAP placed only {registered} of {total} frames, so the room will cover "
                f"part of the drive. {RECORD_BETTER}")
    return None
