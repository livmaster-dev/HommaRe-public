"""The XMM register cache (game.toml [translate] xmm_cache, translate.cache_xmm).

    .venv/bin/python -m pytest -q tools/recomp/tests/test_translate_xmm.py

Text-only, like test_translate_flags.py: whether the cached code computes what
the context form does is the instruction harness's job (test_translate_insns.py,
CACHE_MODES "cached")."""

import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.dirname(HERE))
import translate as T  # noqa: E402
from test_translate_flags import OPEN, RET, call, helper_bodies  # noqa: E402

LOAD = "    xmm_set_f32(c, 0, rdf32((r4_ + 0x4u)));"
ZERO = ["    c->xmm[0][%d] = 0u;" % lane for lane in (1, 2, 3)]
STORE = "    wrf32((r1_ + 0x4u), xmm_f32(c, 0));"


def run(body):
    out = T.cache_xmm([OPEN] + body, 1)
    return None if out is None else "\n".join(out)


def test_only_the_accessors_touch_xmm():
    bodies = helper_bodies()
    for name in T.XMM_FREE_HELPERS:
        if name in bodies:
            assert "xmm" not in bodies[name], name
    for name, body in bodies.items():
        if re.search(r"\bc->xmm\b", body):
            assert T.XmmState.helper(name) is None or name in T._XMM_ACCESSORS, name


def test_lanes_and_accessors_use_the_local():
    text = run([LOAD] + ZERO + [STORE, RET])
    assert "uint32_t x0_[4]; memcpy(x0_, c->xmm[0], 16);" in text
    assert "xmmv_set_f32(x0_, rdf32((r4_ + 0x4u)));" in text
    assert "x0_[3] = 0u;" in text
    assert "wrf32((r1_ + 0x4u), xmmv_f32(x0_));" in text


def test_a_changed_register_is_stored_before_a_call_and_a_return():
    text = run([LOAD] + ZERO + [call("00402000"), STORE, RET])
    lines = text.split("\n")
    at = next(i for i, line in enumerate(lines) if "CALL_FN" in line)
    assert "memcpy(c->xmm[0], x0_, 16); CALL_FN" in lines[at]
    assert lines[at + 1].strip() == "memcpy(x0_, c->xmm[0], 16);"
    # Unchanged since the reload: the return stores nothing.
    assert "memcpy(c->xmm[0]" not in lines[-1]


def test_a_register_only_read_is_never_stored():
    text = run([STORE, call("00402000"), RET])
    assert "memcpy(c->xmm[0]" not in text


def test_block_copies_count_as_writes():
    text = run(["    { uint8_t r_[16]; memcpy(&c->xmm[2][0], r_ + 0, 16); }", RET])
    assert "memcpy(&x2_[0], r_ + 0, 16);" in text
    assert "memcpy(c->xmm[2], x2_, 16);" in text.split("\n")[-1]


def test_a_loop_keeps_the_change():
    text = run(["L_00401000:;", STORE, "    if (r0_) goto L_00401010;", LOAD,
                "    goto L_00401000;", "L_00401010:;", RET])
    assert "memcpy(c->xmm[0], x0_, 16);" in text.split("\n")[-1]


def test_a_register_named_by_a_variable_is_refused():
    assert run(["    xmm_set_f32(c, n_, 0.0f);", RET]) is None
    assert run(["    c->xmm[n_][0] = 0u;", RET]) is None
