"""Store validated PHONE WAVs for the two fixed M3 dialogue replies."""

import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import stat
import tempfile
import wave


REPLIES = {
    "report": "已收到睡眠报告查询请求。",
    "retry": "请再说一遍。",
}
SOX_OUTPUT_OPTIONS = ("-b", "16")
SOX_RATE_EFFECT = ("rate", "-v", "48000")
SOX_GLOBAL_OPTIONS = ("-D",)

_SCHEMA = 1
_FORMAT = {
    "channels": 1,
    "sample_rate_hz": 48_000,
    "encoding": "S16_LE",
    "sox_arguments": [*SOX_GLOBAL_OPTIONS, *SOX_OUTPUT_OPTIONS, *SOX_RATE_EFFECT],
}
_MODEL_FILES = ("model.onnx", "lexicon.txt", "tokens.txt", "phone.fst", "date.fst", "number.fst")
_RUNTIME_FILES = ("libsherpa-onnx-c-api.so", "libonnxruntime.so")
_GENERATION = re.compile(r"generation-[A-Za-z0-9_-]+")
_MAX_WAV_BYTES = 2 * 1024 * 1024
_MAX_MANIFEST_BYTES = 64 * 1024


def _digest(stream) -> str:
    return hashlib.file_digest(stream, "sha256").hexdigest()


def _wav_metadata(path: Path, text: str) -> dict:
    if path.is_symlink() or not path.is_file():
        raise ValueError(f"缓存 WAV 缺失或无效：{path}")
    with path.open("rb") as stream:
        data = stream.read(_MAX_WAV_BYTES + 1)
    if len(data) > _MAX_WAV_BYTES:
        raise ValueError(f"缓存 WAV 超过大小上限：{path}")
    with wave.open(io.BytesIO(data), "rb") as wav:
        if (wav.getnchannels(), wav.getsampwidth(), wav.getframerate(), wav.getcomptype()) != (
            _FORMAT["channels"], 2, _FORMAT["sample_rate_hz"], "NONE"
        ):
            raise ValueError(f"缓存 WAV 需要 48 kHz、S16_LE、单声道：{path}")
        frames = wav.getnframes()
        if not frames or frames * 2 > len(data) or len(wav.readframes(frames)) != frames * 2 or wav.readframes(1):
            raise ValueError(f"缓存 WAV 没有完整的 PCM 帧：{path}")
    return {"text": text, "frames": frames, "sha256": hashlib.sha256(data).hexdigest()}


class ReplyCache:
    def __init__(self, root: Path, model_dir: Path, worker: Path, *, runtime_dir: Path | None = None):
        self.root = root.resolve()
        self.manifest = self.root / "manifest.json"
        self.sources = {"m3_tts_worker": worker, **{name: model_dir / name for name in _MODEL_FILES}}
        if runtime_dir is not None:
            self.sources.update({name: runtime_dir / "lib" / name for name in _RUNTIME_FILES})
        self.fingerprint_key = None
        self.fingerprint = None

    def _source_key(self) -> tuple:
        key = []
        for path in self.sources.values():
            info = path.stat()
            if not stat.S_ISREG(info.st_mode):
                raise ValueError(f"缓存来源需要是普通文件：{path}")
            key.append((info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns))
        return tuple(key), tuple(REPLIES.items())

    def _source_fingerprint(self) -> str:
        key = self._source_key()
        if key != self.fingerprint_key:
            sources = {}
            for name, path in self.sources.items():
                with path.open("rb") as stream:
                    sources[name] = _digest(stream)
            if key != self._source_key():
                raise RuntimeError("计算指纹时 TTS 文件发生变化。")
            identity = {"schema": _SCHEMA, "format": _FORMAT, "replies": REPLIES, "sources": sources}
            encoded = json.dumps(identity, ensure_ascii=False, sort_keys=True).encode("utf-8")
            self.fingerprint = hashlib.sha256(encoded).hexdigest()
            self.fingerprint_key = key
        return self.fingerprint

    def _validated_generation(self) -> Path | None:
        try:
            if self.manifest.is_symlink() or not self.manifest.is_file():
                return None
            with self.manifest.open("rb") as stream:
                data = stream.read(_MAX_MANIFEST_BYTES + 1)
            if len(data) > _MAX_MANIFEST_BYTES:
                return None
            manifest = json.loads(data.decode("utf-8"))
            if not isinstance(manifest, dict) or manifest.get("schema") != _SCHEMA:
                return None
            name = manifest.get("generation")
            metadata = manifest.get("replies")
            if (manifest.get("format") != _FORMAT or not isinstance(name, str) or not _GENERATION.fullmatch(name)
                    or not isinstance(metadata, dict) or metadata.keys() != REPLIES.keys()):
                return None
            directory = self.root / name
            if directory.is_symlink() or not directory.is_dir():
                return None
            for reply_id, text in REPLIES.items():
                if metadata[reply_id] != _wav_metadata(directory / f"{reply_id}.wav", text):
                    return None
            if manifest.get("source_sha256") == self._source_fingerprint():
                return directory
        except (EOFError, OSError, RecursionError, RuntimeError, ValueError, wave.Error):
            pass
        return None

    def lookup(self, text: str) -> Path | None:
        """Return a matching fixed-reply WAV, or a miss if the cache cannot be verified."""
        for reply_id, reply in REPLIES.items():
            if reply == text:
                directory = self._validated_generation()
                return directory / f"{reply_id}.wav" if directory is not None else None
        return None

    def prepare(self, render) -> None:
        """Render both replies into a private generation and publish them together."""
        if self._validated_generation() is not None:
            return
        fingerprint = self._source_fingerprint()
        self.root.mkdir(mode=0o700, parents=True, exist_ok=True)
        directory = Path(tempfile.mkdtemp(prefix="generation-", dir=self.root))
        pending = directory / ".manifest.json"
        try:
            metadata = {}
            for reply_id, text in REPLIES.items():
                path = directory / f"{reply_id}.wav"
                render(path, text)
                metadata[reply_id] = _wav_metadata(path, text)
                with path.open("rb+") as stream:
                    os.fsync(stream.fileno())
            if self._source_fingerprint() != fingerprint:
                raise RuntimeError("生成缓存时 TTS 文件发生变化。")
            manifest = {"schema": _SCHEMA, "generation": directory.name, "format": _FORMAT,
                        "source_sha256": fingerprint, "replies": metadata}
            with pending.open("x", encoding="utf-8") as stream:
                json.dump(manifest, stream, ensure_ascii=False, indent=2)
                stream.write("\n")
                stream.flush()
                os.fsync(stream.fileno())
        except BaseException:
            shutil.rmtree(directory, ignore_errors=True)
            raise

        # Readers keep any already validated paths when this pointer switches.
        try:
            os.replace(pending, self.manifest)
        except OSError:
            shutil.rmtree(directory, ignore_errors=True)
            raise
