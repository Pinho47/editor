# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

"""Exercise the Editor export path and independently decode/measure its outputs.

Runs locally; never publishes. Evidence and generated media stay in a new audit
directory. A repeated run requires another directory to preserve earlier evidence.
"""
from __future__ import annotations

import argparse
import copy
from fractions import Fraction
import hashlib
import json
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parent.parent


def sha256(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main() -> int:
    sys.stdout.reconfigure(errors="backslashreplace")
    sys.stderr.reconfigure(errors="backslashreplace")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build/Release")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--ffmpeg-dir", type=Path, default=Path(os.environ["EDITOR_FFMPEG_DIR"]) / "bin" if os.environ.get("EDITOR_FFMPEG_DIR") else None,
                        help="Pasta bin do FFmpeg (ou EDITOR_FFMPEG_DIR)")
    parser.add_argument("--qt-dir", type=Path, default=Path(os.environ["EDITOR_QT_DIR"]) if os.environ.get("EDITOR_QT_DIR") else None,
                        help="Qt 6.8.3 msvc2022_64 (ou EDITOR_QT_DIR)")
    parser.add_argument("--limit", type=int, default=0, help="Run the first N cases for a focused recheck")
    parser.add_argument("--resume", action="store_true", help="Resume evidence only when executable and source hashes match")
    args = parser.parse_args()
    if args.ffmpeg_dir is None or args.qt_dir is None:
        parser.error("--ffmpeg-dir e --qt-dir sao obrigatorios (ou defina EDITOR_FFMPEG_DIR e EDITOR_QT_DIR)")
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=args.resume)
    binary = args.build_dir.resolve() / "bin"
    ffmpeg, ffprobe = args.ffmpeg_dir / "ffmpeg.exe", args.ffmpeg_dir / "ffprobe.exe"
    environment = os.environ.copy()
    path_entries = [ROOT / "build/_audit/verified-runtime", args.qt_dir / "bin", args.ffmpeg_dir]
    if os.environ.get("EDITOR_RUNTIME_DIR"):
        path_entries.append(Path(os.environ["EDITOR_RUNTIME_DIR"]))
    environment["PATH"] = os.pathsep.join(map(str, path_entries)) + os.pathsep + environment.get("PATH", "")
    environment["QT_QPA_PLATFORM_PLUGIN_PATH"] = str(args.qt_dir / "plugins/platforms")
    environment["EDITOR_EXPORT_PROFILE"] = "1"
    environment.pop("EDITOR_EXPORT_DISABLE_GPU_PROCESSING", None)
    creationflags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
    report = {"build": str(args.build_dir.resolve()), "method": "Actual Editor ViewModel export; independent FFmpeg full decode, stream/packet inspection, SSIM and audio comparison",
              "executable_sha256": sha256(binary / "ExportComparisonBench.exe"),
              "editor_sha256": sha256(binary / "editor.exe"), "cases": [], "failures": []}
    if args.resume:
        previous = json.loads((out / "results.json").read_text(encoding="utf-8"))
        for key in ("executable_sha256", "editor_sha256"):
            if previous[key] != report[key]:
                raise RuntimeError("Cannot mix results from different application builds")
        report = previous

    def save():
        (out / "results.json").write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")

    def run(command, *, env=None, timeout=240, log=None):
        result = subprocess.run(list(map(str, command)), env=env or environment,
            capture_output=True, timeout=timeout, creationflags=creationflags)
        if log:
            log.write_bytes(result.stdout + result.stderr)
        if result.returncode:
            raise RuntimeError(f"exit={result.returncode}: {command[0]}: " + result.stderr.decode("utf-8", errors="replace")[-1600:])
        return result

    discovery = run([binary / "TestEncoderMatrix.exe"], log=out / "encoder-discovery.log")
    discovery_text = (discovery.stdout + discovery.stderr).decode("utf-8", errors="replace")
    supported = [("h264", "software"), ("hevc", "software"), ("av1", "software")]
    for codec, backend in re.findall(r"\[EncoderMatrix\] (h264|hevc|av1) / (nvidia|amd|intel) ->", discovery_text):
        if (codec, backend) not in supported:
            supported.append((codec, backend))
    report["available_codec_backend_pairs"] = supported
    report["unavailable_capabilities"] = [line.strip() for line in discovery_text.splitlines() if "[indisponivel]" in line]
    sources = {}
    for name, width, height in [("uhd", 3840, 2160), ("portrait", 720, 1280)]:
        source = out / f"source-{name}.mp4"
        if args.resume:
            if sha256(source) != report["sources_sha256"][name]:
                raise RuntimeError("Fixture hash changed")
            sources[name] = source
            continue
        run([ffmpeg, "-v", "error", "-f", "lavfi", "-i", f"testsrc2=size={width}x{height}:rate=60",
             "-f", "lavfi", "-i", "aevalsrc=0.3*sin(2*PI*(220*t+75*t*t)):s=48000",
             "-t", "2", "-c:v", "libx264", "-preset", "ultrafast", "-qp", "0", "-pix_fmt", "yuv420p",
             "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", "tv",
             "-c:a", "aac", "-b:a", "192k", source], log=out / f"source-{name}.log")
        sources[name] = source
    source = out / "source-resample.mkv"
    if args.resume:
        if sha256(source) != report["sources_sha256"]["resample"]:
            raise RuntimeError("Fixture hash changed")
    else:
        run([ffmpeg, "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=24",
             "-f", "lavfi", "-i", "aevalsrc=0.3*sin(2*PI*(220*t+75*t*t)):s=44100",
             "-t", "2", "-c:v", "ffv1", "-level", "3", "-c:a", "pcm_s16le", source], log=out / "source-resample.log")
    sources["resample"] = source
    report["sources_sha256"] = {name: sha256(path) for name, path in sources.items()}
    cases = []
    for codec, backend in supported:
        for width, height, bitrate in [(1280, 720, 8), (1920, 1080, 50), (1920, 1080, 500), (3840, 2160, 500)]:
            cases.append(dict(codec=codec, backend=backend, width=width, height=height, bitrate=bitrate, fps=60, source="uhd"))
    for backend in [backend for codec, backend in supported if codec == "h264"]:
        cases.append(dict(codec="h264", backend=backend, width=720, height=1280, bitrate=50, fps=60, source="portrait"))
        cases.append(dict(codec="h264", backend=backend, width=1280, height=720, bitrate=50, fps=60, source="uhd", cut=.513, duration=1.0))
        cases.append(dict(codec="h264", backend=backend, width=1280, height=720, bitrate=50, fps=60, source="resample"))
        cases.append(dict(codec="h264", backend=backend, width=1280, height=720, bitrate=50, fps=60, source="uhd", composed=True))
    cases.append(dict(codec="h264", backend="software", width=1280, height=720, bitrate=50, fps=30000/1001, source="uhd"))
    for width, height in [(1920, 1080), (3840, 2160)]:
        cases.append(dict(codec="hevc", backend="auto", width=width, height=height, bitrate=500, fps=60, source="uhd"))
    cases = cases[:1] + [case for case in cases[1:] if "cut" in case] + [case for case in cases[1:] if "cut" not in case]
    if args.limit > 0:
        cases = cases[:args.limit]
    template_project = None
    for index, case in enumerate(cases):
        label = f'{index:02d}-{case["codec"]}-{case["backend"]}-{case["width"]}x{case["height"]}-{case["bitrate"]}M'
        directory = out / label
        existing = next((item for item in report["cases"] if item["label"] == label), None)
        if existing and existing["status"] in ("pass", "unsupported"):
            if template_project is None:
                template_project = json.loads((directory / "project.editorproj").read_text(encoding="utf-8"))
            print("[RESUME] " + label, flush=True)
            continue
        directory.mkdir(exist_ok=args.resume)
        source, output = sources[case["source"]], directory / "export.mp4"
        result = dict(case, label=label, status="running")
        if existing:
            report["cases"].remove(existing)
            report["failures"] = [failure for failure in report["failures"] if failure != label]
        report["cases"].append(result)
        save()
        print("[RUN] " + label, flush=True)
        try:
            project = directory / "project.editorproj"
            if "cut" in case or case.get("composed"):
                data = copy.deepcopy(template_project)
                sequence = data["sequences"][0]
                sequence["width"], sequence["height"] = case["width"], case["height"]
                for track in sequence["tracks"]:
                    for clip in track["clips"]:
                        if "cut" in case:
                            clip["sourceInTicks"] = round(case["cut"] * clip["sourceInDen"] / clip["sourceInNum"])
                            clip["durationTicks"] = round(case["duration"] * clip["durationDen"] / clip["durationNum"])
                        if case.get("composed") and track["type"] == "video":
                            clip.update(effectPreset=2, cropLeft=.08, cropRight=.05, flipHorizontal=True, vignette=.2)
                if case.get("composed"):
                    title = copy.deepcopy(sequence["tracks"][0]["clips"][0])
                    title.update(id="audit-title", assetId="", isText=True, textContent="Auditoria de exportação",
                        textFontSize=64, effectPreset=0, cropLeft=0, cropRight=0, flipHorizontal=False, vignette=0,
                        textInAnimation=1, textOutAnimation=1, positionY=100)
                    sequence["tracks"].append(dict(id="audit-title-track", type="video", name="Audit title", clips=[title], muted=False, locked=False, volume=1))
                project.write_text(json.dumps(data), encoding="utf-8")
            case_env = environment | {"EDITOR_BENCH_" + key: str(value) for key, value in
                {"WIDTH": case["width"], "HEIGHT": case["height"], "FPS": case["fps"],
                 "BITRATE": case["bitrate"], "CODEC": case["codec"]}.items()}
            begin = time.monotonic()
            run([binary / "ExportComparisonBench.exe", source, output, case["backend"], directory / "render.json", project],
                env=case_env, timeout=600, log=directory / "editor.log")
            result["wall_seconds"] = time.monotonic() - begin
            render = json.loads((directory / "render.json").read_text(encoding="utf-8"))
            if template_project is None:
                template_project = json.loads(project.read_text(encoding="utf-8"))
            if not render["success"] or not render["expected_encoder_verified"]:
                raise RuntimeError("Editor did not use the requested encoder successfully")
            result["encoder"] = render["used_encoder"]
            run([ffmpeg, "-v", "error", "-xerror", "-i", output, "-map", "0:v:0", "-map", "0:a:0", "-f", "null", "-"],
                timeout=180, log=directory / "full-decode.log")
            probe = json.loads(run([ffprobe, "-v", "error", "-count_frames", "-show_streams", "-show_format", "-of", "json", output],
                log=directory / "probe.json").stdout)
            video = next(stream for stream in probe["streams"] if stream["codec_type"] == "video")
            audio = next(stream for stream in probe["streams"] if stream["codec_type"] == "audio")
            assert video["codec_name"] == case["codec"]
            assert (video["width"], video["height"]) == (case["width"], case["height"])
            assert abs(float(Fraction(video["avg_frame_rate"])) - case["fps"]) < .001
            assert int(video["nb_read_frames"]) == int(render["expected_frames"])
            assert audio["codec_name"] == "aac" and audio["sample_rate"] == "48000" and audio["channels"] == 2
            duration = case.get("duration", 2)
            assert abs(float(video["duration"]) - duration) <= 1 / case["fps"] + .002
            assert abs(float(audio["duration"]) - duration) < .05
            assert video.get("color_space") == "bt709" and video.get("color_range") == "tv"
            packets = json.loads(run([ffprobe, "-v", "error", "-select_streams", "v:0", "-show_packets", "-show_entries",
                "packet=dts_time,pts_time,duration_time", "-of", "json", output], log=directory / "packets.json").stdout)["packets"]
            dts = [float(packet["dts_time"]) for packet in packets]
            assert all(b > a for a, b in zip(dts, dts[1:])), "Non-monotonic decode timestamps"
            assert all(float(packet["duration_time"]) > 0 for packet in packets)
            result["video_mbps"] = int(video["bit_rate"]) / 1e6
            result["decoded_frames"] = int(video["nb_read_frames"])
            if (case["width"], case["height"]) in [(3840, 2160), (720, 1280)]:
                comparison = run([ffmpeg, "-v", "info", "-i", source, "-i", output, "-filter_complex",
                    "[0:v]setpts=PTS-STARTPTS[ref];[1:v]setpts=PTS-STARTPTS[dist];[dist][ref]ssim=shortest=1",
                    "-an", "-f", "null", "-"], timeout=180, log=directory / "ssim.log")
                text = comparison.stderr.decode("utf-8", errors="replace")
                result["ssim"] = float(re.findall(r"All:([\d.]+)", text)[-1])
                assert result["ssim"] > .96, f'Unexpected fidelity loss: SSIM={result["ssim"]}'
            import numpy as np
            def audio_samples(path, at=0):
                raw = run([ffmpeg, "-v", "error", "-i", path, "-map", "0:a:0", "-af",
                    f"atrim=start={at}:duration={duration},asetpts=PTS-STARTPTS",
                    "-ac", "1", "-ar", "48000", "-f", "f32le", "pipe:1"]).stdout
                return np.frombuffer(raw, dtype="<f4").astype(np.float64)
            reference, measured = audio_samples(source, case.get("cut", 0)), audio_samples(output)
            length = min(len(reference), len(measured))
            a, b = reference[:length], measured[:length]
            a, b = a - a.mean(), b - b.mean()
            result["audio_correlation_at_zero"] = float(np.dot(a, b) / (np.linalg.norm(a) * np.linalg.norm(b)))
            nfft = 1 << (2 * length - 1).bit_length()
            correlation = np.fft.irfft(np.conj(np.fft.rfft(a, nfft)) * np.fft.rfft(b, nfft), nfft)
            lags = np.arange(-4800, 4801)
            peak = int(np.argmax(correlation[lags % nfft]))
            result["audio_delay_ms"] = float(lags[peak] / 48)
            assert result["audio_correlation_at_zero"] > .95, "Audio content/timing differs from source"
            assert abs(result["audio_delay_ms"]) < 2, "Audio synchronization differs by at least 2 ms"
            result["status"] = "pass"
            print(f'[PASS] {label} frames={result["decoded_frames"]} bitrate={result["video_mbps"]:.2f} Mbps', flush=True)
        except Exception as error:
            result["status"], result["error"] = "fail", str(error)
            render_path = directory / "render.json"
            rejected = json.loads(render_path.read_text(encoding="utf-8")) if render_path.exists() else {}
            if case["backend"] in ("nvidia", "amd", "intel") and (rejected.get("can_retry_on_cpu")
                    or rejected.get("message", "").startswith("Erro ao inicializar")):
                suffix = {"nvidia": "nvenc", "amd": "amf", "intel": "qsv"}[case["backend"]]
                encoder = {"h264": "h264", "hevc": "hevc", "av1": "av1"}[case["codec"]] + "_" + suffix
                probe = subprocess.run(list(map(str, [ffmpeg, "-v", "error", "-f", "lavfi", "-i",
                    f'color=size={case["width"]}x{case["height"]}:rate={case["fps"]}', "-frames:v", "1", "-c:v", encoder,
                    "-pix_fmt", "nv12", "-b:v", f'{case["bitrate"]}M', "-bf", "2", "-f", "null", "-"])),
                    env=environment, capture_output=True, timeout=30, creationflags=creationflags)
                (directory / "independent-capability.log").write_bytes(probe.stdout + probe.stderr)
                if probe.returncode and not output.exists() and not list(directory.glob("*.part.mp4")):
                    result["status"] = "unsupported"
                    result["rejected_cleanly"] = True
            if result["status"] == "fail":
                report["failures"].append(label)
            save()
            print(f'[{result["status"].upper()}] {label}: {error}', flush=True)
        save()
    report["source_files_preserved"] = all(sha256(sources[name]) == digest for name, digest in report["sources_sha256"].items())
    composed = [case for case in report["cases"] if case.get("composed") and case["status"] == "pass"]
    if len(composed) >= 2:
        left, right = out / composed[0]["label"] / "export.mp4", out / composed[1]["label"] / "export.mp4"
        comparison = run([ffmpeg, "-v", "info", "-i", left, "-i", right, "-filter_complex", "[0:v][1:v]ssim=shortest=1",
            "-an", "-f", "null", "-"], timeout=180, log=out / "composition-parity.log")
        report["composition_cpu_gpu_ssim"] = float(re.findall(r"All:([\d.]+)", comparison.stderr.decode("utf-8", errors="replace"))[-1])
        if report["composition_cpu_gpu_ssim"] < .94:
            report["failures"].append("CPU/GPU composition parity")
    report["passed"] = sum(case["status"] == "pass" for case in report["cases"])
    report["unsupported"] = sum(case["status"] == "unsupported" for case in report["cases"])
    save()
    print(f'Summary: {report["passed"]} rendered; {report["unsupported"]} unsupported device configurations; failures={len(report["failures"])}', flush=True)
    return 0 if not report["failures"] and report["source_files_preserved"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
