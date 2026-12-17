"""Launch records (launches.jsonl) and what this PC has learned from them:
how long each stage of opening a Windows app usually takes from each
starting point, so the loading window can say how long is left and only
says "taking longer" when a stage really is. No D-Bus here, so it can be
tested on its own and read by the command line.

A record is one JSON object per line. Each launch has an id; when the
result changes (wildos-rdp said "failed", then the app showed after all)
a second line with the same id follows, and the last one counts: result
"visible_late" then, with first_window and why it was thought to have
failed (reason, failed_stage, ended).
"""

import json
import os
import statistics

# The stages of a launch, in order, as wildos-rdp names them.
STAGES = ("starting", "preparing", "signing_in", "opening", "almost")
# How many recent launches from the same starting point the medians use,
# and how many a stage needs before its time is trusted.
RECENT = 10
TRUSTED = 3
# Only the tail of the file is read: a year of launches is a few thousand
# lines, and the medians only need the last few of each kind.
TAIL_BYTES = 512 * 1024


def key(came_from, via):
    return f"{came_from or 'running'}/{via or 'new connection'}"


def read(path, tail=TAIL_BYTES):
    """The records, oldest first, the last line of each launch id only."""
    try:
        with open(path, "rb") as f:
            size = os.fstat(f.fileno()).st_size
            f.seek(max(0, size - tail))
            data = f.read().decode("utf-8", "replace")
    except OSError:
        return []
    lines = data.splitlines()
    if size > tail and lines:
        lines = lines[1:]
    out, where = [], {}
    for line in lines:
        try:
            rec = json.loads(line)
        except ValueError:
            continue
        if not isinstance(rec, dict):
            continue
        lid = rec.get("launch")
        if lid and lid in where:
            out[where[lid]] = None
        if lid:
            where[lid] = len(out)
        out.append(rec)
    return [r for r in out if r is not None]


def append(path, rec):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "a", encoding="utf-8") as f:
        f.write(json.dumps(rec) + "\n")


def durations(rec):
    """Seconds spent in each stage of one visible launch: from the stage's
    start to the next known stage's, the last one up to the app being
    visible."""
    stages = rec.get("stages")
    end = rec.get("first_window")
    if rec.get("result", "visible") != "visible" or not isinstance(stages, dict) or not isinstance(end, (int, float)):
        return {}
    known = sorted(((s, t) for s, t in stages.items() if s in STAGES and isinstance(t, (int, float))),
                   key=lambda st: (st[1], STAGES.index(st[0])))
    out = {}
    for i, (stage, began) in enumerate(known):
        until = known[i + 1][1] if i + 1 < len(known) else end
        out[stage] = round(max(0.0, until - began), 3)
    return out


def learn(records, recent=RECENT):
    """{key: {stage: {"median": s, "n": count}}} from the last `recent`
    visible launches of each starting point that went through that stage."""
    by_key = {}
    for rec in records:
        d = durations(rec)
        if not d:
            continue
        k = key(rec.get("from"), rec.get("via"))
        for stage, seconds in d.items():
            by_key.setdefault(k, {}).setdefault(stage, []).append(seconds)
    out = {}
    for k, stages in by_key.items():
        out[k] = {}
        for stage, values in stages.items():
            values = values[-recent:]
            out[k][stage] = {"median": round(statistics.median(values), 2), "n": len(values)}
    return out


def expected(learned, k):
    """The trusted medians for one starting point: {stage: seconds}."""
    return {s: v["median"] for s, v in (learned.get(k) or {}).items()
            if isinstance(v, dict) and v.get("n", 0) >= TRUSTED and s in STAGES}


def remaining(learned, k, stage, in_stage):
    """Seconds until the app is likely visible, from this stage with
    `in_stage` seconds spent in it already, or -1 when this PC doesn't know
    yet. Only stages this starting point has gone through count."""
    exp = expected(learned, k)
    if stage not in exp:
        return -1.0
    total = max(0.0, exp[stage] - in_stage)
    for later in STAGES[STAGES.index(stage) + 1:]:
        total += exp.get(later, 0.0)
    return round(total, 2)


def late_after(learned, k, stage):
    """When a stage counts as taking longer than usual: 1.5 times its median
    plus 3 s, or -1 when unknown."""
    exp = expected(learned, k)
    return round(exp[stage] * 1.5 + 3, 2) if stage in exp else -1.0


def summary(rec):
    """The last launch for Settings: {"app", "seconds", "result", "reason",
    "stages": [{"stage", "seconds"}]}, None without one."""
    if not isinstance(rec, dict):
        return None
    d = durations(rec)
    # An app that showed after its launch was recorded as failed opened, if
    # late: Settings says so, with its time.
    late = rec.get("result") == "visible_late"
    result = "visible" if late else rec.get("result", "visible")
    return {
        "launch": rec.get("launch", ""),
        "app": rec.get("name") or rec.get("app") or "",
        "result": result,
        "late": late,
        "reason": "" if late else rec.get("reason", ""),
        "seconds": rec.get("first_window") if result == "visible" else rec.get("ended"),
        "from": rec.get("from"),
        "at": rec.get("at"),
        "stages": [{"stage": s, "seconds": d[s]} for s in STAGES if s in d],
    }
