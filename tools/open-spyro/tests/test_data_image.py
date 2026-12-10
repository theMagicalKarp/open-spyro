"""data-image: asm data -> bytes, checked against spimdisasm's comments."""

import pytest

from open_spyro import data_image


@pytest.mark.parametrize("seg", data_image.segments(), ids=lambda s: s.name)
def test_bytes_match_comments(seg: data_image.Segment) -> None:
    assert data_image.comment_mismatches(seg) == []


@pytest.mark.parametrize("seg", data_image.segments(), ids=lambda s: s.name)
def test_ranges_end_at_text_and_file_end(seg: data_image.Segment) -> None:
    ranges, _ = data_image.build(seg)
    assert ranges[0].off + len(ranges[0].data) == seg.text_off
    assert ranges[-1].off + len(ranges[-1].data) == seg.base_off + seg.size


def test_unescape() -> None:
    assert data_image.unescape(r"a\n\\S0\x1B\"\101") == b'a\n\\S0\x1b"A'
