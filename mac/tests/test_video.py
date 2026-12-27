import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from video import MessageReader, parse_frame, parse_status  # noqa: E402


def frame_message(seq, ns, jpeg):
    payload = seq.to_bytes(4, "big") + ns.to_bytes(8, "big") + jpeg
    return bytes([1]) + len(payload).to_bytes(4, "big") + payload


def test_reader_splits_messages_across_chunks():
    msg = frame_message(7, 9, b"\xff\xd8")
    r = MessageReader()
    assert r.feed(msg[:3]) == []
    assert r.feed(msg[3:] + msg) == [(1, msg[5:]), (1, msg[5:])]


def test_parse_frame():
    assert parse_frame((7).to_bytes(4, "big") + (9).to_bytes(8, "big") + b"\xff\xd8") == (7, 9, b"\xff\xd8")


def test_parse_status():
    assert parse_status(b'{"recording":true,"seconds":1.5}')["recording"] is True
