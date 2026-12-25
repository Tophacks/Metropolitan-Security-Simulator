# SPDX-License-Identifier: Apache-2.0
"""Optional outside intelligence for the few officers the Director follows.

    python Tools/command_centre/server.py                 # in one terminal; follow one or more officers in the dashboard
    python Tools/officer_adviser/adviser.py               # in another: built-in rules, no model needed
    python Tools/officer_adviser/adviser.py --command "python my_model.py"

With --command, the program is started once per question. It reads one JSON object on standard input (what is known about the
officer, and the names it may use) and prints one on standard output, with every field optional:

    {"activity": "rest", "approach": "dialogue", "strength": 0.8}

The officer is free to ignore it: advice moves a score by at most 0.15, lasts one day, and cannot argue for firmness where the
rules ask for restraint. If the program fails, is slow or answers nonsense, nothing is sent and the officer simply carries on.
Advice is recorded in the save as a command, so a replay needs neither this program nor any model.
"""
from __future__ import annotations

import argparse
import json
import shlex
import subprocess
import sys
import time
import urllib.error
import urllib.request
from urllib.parse import urlparse


def rules(question):
    """A plain stand-in for a model: a sensible mentor."""
    officer, scene = question["officer"], question.get("scene")
    if officer["stress"] > 0.55 or officer["fatigue"] > 0.6:
        activity = "talk_to_colleague" if question["traits"]["extraversion"] > 0.5 else "rest"
    elif question["reports_due"] > 1:
        activity = "write_report"
    elif min(question["craft"].values()) < 0.4:
        activity = "study"
    else:
        activity = "community_contact"
    approach = "assess" if scene and scene["doubt"] > 0.25 else "dialogue"
    return {"activity": activity, "approach": approach, "strength": 0.7}


def ask_program(command, question, timeout):
    done = subprocess.run(command, input=json.dumps(question), capture_output=True, text=True, timeout=timeout)
    if done.returncode:
        raise ValueError(f"the program ended with status {done.returncode}")
    return json.loads(done.stdout)


def to_command(person, advice, activities, approaches):
    """Checks an answer and turns it into a command. Raises ValueError when it makes no sense."""
    if not isinstance(advice, dict):
        raise ValueError("expected a JSON object")
    chosen = []
    for key, names in (("activity", activities), ("approach", approaches)):
        name = advice.get(key)
        if name is not None and name not in names:
            raise ValueError(f"unknown {key}: {name!r:.60}")
        chosen.append(-1 if name is None else names.index(name))
    strength = advice.get("strength", 1)
    if isinstance(strength, bool) or not isinstance(strength, (int, float)) or not -1 <= strength <= 1:
        raise ValueError("strength must be a number between -1 and 1")
    return None if chosen == [-1, -1] else {"type": "advise_officer", "a": person, "b": chosen[0], "c": chosen[1], "x": strength}


class Centre:
    def __init__(self, url):
        if urlparse(url).hostname not in ("localhost", "127.0.0.1"):
            raise SystemExit("the command centre runs on this computer only")
        self.url = url.rstrip("/")

    def call(self, path, body=None):
        request = urllib.request.Request(self.url + path, None if body is None else json.dumps(body).encode(), {"Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(request, timeout=30) as reply:
                return json.load(reply)
        except urllib.error.HTTPError as e:
            return json.load(e)


def round_of_advice(centre, adviser, last, every, report=print):
    """Asks once about each followed officer whose last advice is older than `every` simulated seconds. Returns how many took it."""
    state, names, sent = centre.call("/api/state")["state"], centre.call("/api/map"), 0
    for officer in state["followed"]:
        person = officer["id"]
        if 0 <= state["now"] - last.get(person, -every) < every:
            continue
        last[person] = state["now"]
        question = centre.call(f"/api/detail?kind=officer&id={person}")
        question.update(activities=names["activities"], approaches=names["approaches"], clock=state["clock"])
        try:
            command = to_command(person, adviser(question), names["activities"], names["approaches"])
        except (ValueError, OSError, KeyError, subprocess.SubprocessError) as problem:
            report(f"{officer['name']}: no advice ({problem})")
            continue
        if command is None:
            continue
        reply = centre.call("/api/command", command)
        if "error" in reply:
            report(f"{officer['name']}: refused ({reply['error']})")
            continue
        sent += 1
        report(f"{state['clock']}  {officer['name']}: " + ", ".join(n for n in (names["activities"][command["b"]] if command["b"] >= 0 else "", names["approaches"][command["c"]] if command["c"] >= 0 else "") if n))
    return sent


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--url", default="http://127.0.0.1:8710")
    ap.add_argument("--command", help="program that answers; without it, built-in rules do")
    ap.add_argument("--timeout", type=float, default=30, help="seconds the program may take")
    ap.add_argument("--every", type=float, default=8, help="simulated hours between questions about the same officer")
    ap.add_argument("--once", action="store_true", help="ask about each followed officer once and stop")
    a = ap.parse_args()
    if a.every <= 0:
        ap.error("--every must be positive")
    command = shlex.split(a.command) if a.command else None
    adviser = (lambda q: ask_program(command, q, a.timeout)) if command else rules
    centre, last = Centre(a.url), {}
    try:
        while True:
            round_of_advice(centre, adviser, last, a.every * 3600)
            if a.once:
                return
            time.sleep(1)
    except urllib.error.URLError as e:
        sys.exit(f"cannot reach the command centre at {a.url}: {e.reason}")
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
