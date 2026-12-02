#!/usr/bin/env python3
"""Reset the Cramberry demo account to a believable student's week and print a demo cue card.

Run against a running backend:  python3 demo/reset_demo.py [--api http://127.0.0.1:8080]

Every run converges to the same shape: it wipes Sam's courses, tasks, schedule and shares,
rebuilds them from WEEK below with due dates relative to today (US Central), generates this
week's plan, and writes demo/CUE_CARD.md from the plan it just made.
"""

import argparse
import json
import sys
import time
import urllib.error
import urllib.request
from dataclasses import dataclass
from datetime import datetime, timedelta, timezone
from pathlib import Path

OFFSET_MIN = -360
LOCAL = timezone(timedelta(minutes=OFFSET_MIN))
DAYS = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
DAY_NAMES = ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"]
DEMO_DIR = Path(__file__).resolve().parent

SAM = {"email": "student@cramberry.test", "password": "Cramberry123", "name": "Sam Rivera"}
FRIEND = {"email": "friend@cramberry.test", "password": "Cramberry123", "name": "Jordan Park"}


@dataclass(frozen=True)
class CourseSpec:
    code: str
    name: str
    meetings: tuple  # (day, start, end), local time


@dataclass(frozen=True)
class TaskSpec:
    key: str
    course: str
    title: str
    due_day: object  # "Mon".."Sun" of the current week, or -1 for yesterday
    due_time: str
    minutes: int
    status: str
    priority: int
    short: str  # how the presenter names it out loud


COURSES = [
    CourseSpec("CS 3354", "Software Engineering",
               (("Mon", "10:00", "11:15"), ("Wed", "10:00", "11:15"), ("Fri", "13:00", "14:15"))),
    CourseSpec("MATH 2418", "Linear Algebra", (("Tue", "11:30", "12:45"), ("Thu", "11:30", "12:45"))),
    CourseSpec("PHYS 2325", "Mechanics", (("Mon", "14:30", "15:45"), ("Wed", "14:30", "15:45"))),
    CourseSpec("ECS 3390", "Professional Communication", (("Tue", "16:00", "17:15"), ("Thu", "16:00", "17:15"))),
]

TASKS = [
    TaskSpec("hw7", "PHYS 2325", "PHYS 2325 Homework 7", "Thu", "23:59", 120, "IN_PROGRESS", 1, "Homework 7"),
    TaskSpec("ps9", "MATH 2418", "MATH 2418 Problem Set 9", "Fri", "23:59", 90, "NOT_STARTED", 2, "Problem Set 9"),
    TaskSpec("essay", "ECS 3390", "ECS 3390 Persuasive Essay draft", "Sat", "23:59", 180, "NOT_STARTED", 2, "essay"),
    TaskSpec("slides", "CS 3354", "CS 3354 Final presentation slides", "Wed", "09:00", 120, "COMPLETED", 2, "slides"),
    TaskSpec("lab5", "PHYS 2325", "PHYS 2325 Lab report 5", -1, "23:59", 60, "NOT_STARTED", 2, "Lab report 5"),
]

WEEKDAY_HOURS = ("12:00", "22:00")
WEEKEND_HOURS = ("10:00", "18:00")
PREFS = {
    "studyHours": [{"day": d, "start": WEEKDAY_HOURS[0], "end": WEEKDAY_HOURS[1]} for d in DAYS[:5]]
    + [{"day": d, "start": WEEKEND_HOURS[0], "end": WEEKEND_HOURS[1]} for d in DAYS[5:]],
    "maxStudyMinutesPerDay": 240,
    "sessionMinutes": 60,
    "breakMinutes": 15,
    "personalTime": [],
}

# The failure beat moves a block onto the Friday CS 3354 lecture.
MOVE_TARGET = ("Fri", "13:30")
MOVE_PREFERENCE = ["essay", "ps9", "lab5"]  # hw7 is due Thursday, so a Friday move would fail twice
# The demo is in the Wednesday CS 3354 class (10:00-11:15); the block must still be ahead then.
DEMO_SAFE_AFTER = ("Wed", "15:00")


class ApiError(Exception):
    def __init__(self, method, path, status, body):
        self.status = status
        self.body = body
        super().__init__(f"{method} {path} -> {status}: {json.dumps(body)}")


class Api:
    def __init__(self, base):
        self.base = base.rstrip("/")
        self.token = None

    def call(self, method, path, body=None, headers_out=None):
        data = None if body is None else json.dumps(body).encode()
        req = urllib.request.Request(self.base + path, data=data, method=method)
        req.add_header("Content-Type", "application/json")
        if self.token:
            req.add_header("Authorization", "Bearer " + self.token)
        try:
            with urllib.request.urlopen(req, timeout=60) as res:
                if headers_out is not None:
                    headers_out.update((k.lower(), v) for k, v in res.headers.items())
                raw = res.read()
        except urllib.error.HTTPError as e:
            raw = e.read()
            try:
                parsed = json.loads(raw)
            except ValueError:
                parsed = raw.decode(errors="replace")
            raise ApiError(method, path, e.code, parsed) from None
        return json.loads(raw) if raw else None

    def ticket(self, method, path, body=None):
        """Calls a route that may queue a background re-plan and returns its ticket (or 0)."""
        headers = {}
        result = self.call(method, path, body, headers)
        return result, int(headers.get("x-replan-ticket", 0))


def sign_in(base, account):
    """Logs in, registering the account first if it doesn't exist. Returns an Api with its token."""
    api = Api(base)
    creds = {"email": account["email"], "password": account["password"]}
    try:
        session = api.call("POST", "/api/auth/login", creds)
    except ApiError as e:
        if e.status != 401:
            raise
        try:
            session = api.call("POST", "/api/auth/register",
                               {**creds, "name": account["name"], "utcOffsetMinutes": OFFSET_MIN})
        except ApiError as reg:
            if reg.status == 409:
                sys.exit(f"{account['email']} exists but its password isn't the demo password; reset it by hand.")
            raise
        print(f"Registered {account['email']}")
    api.token = session["token"]
    student = session["student"]
    if student["name"] != account["name"] or student["utcOffsetMinutes"] != OFFSET_MIN:
        api.call("PATCH", "/api/users/me", {"name": account["name"], "utcOffsetMinutes": OFFSET_MIN})
    return api


def wait_for_replan(api, ticket, timeout=90):
    """Waits until the background re-plan covering `ticket` (and every earlier one) has finished."""
    if not ticket:
        return
    deadline = time.time() + timeout
    while time.time() < deadline:
        state = api.call("GET", f"/api/agent/replans/{ticket}")["state"]
        if state != "pending":
            return
        time.sleep(0.4)
    sys.exit(f"Background re-plan {ticket} didn't finish in {timeout}s")


def wipe(api, friend_email):
    last = 0
    for t in api.call("GET", "/api/tasks"):
        last = max(last, api.ticket("DELETE", f"/api/tasks/{t['id']}")[1])
    for c in api.call("GET", "/api/courses"):
        last = max(last, api.ticket("DELETE", f"/api/courses/{c['id']}")[1])
    # The friend's share stays, so reruns don't send Jordan a new notification each time.
    for s in api.call("GET", "/api/schedule/shares")["shares"]:
        if s.get("recipientEmail", "").lower() != friend_email:
            api.call("DELETE", f"/api/schedule/shares/{s['id']}")
    # Deleting tasks queues re-plans; clear the schedule only once they have finished.
    wait_for_replan(api, last)
    api.call("DELETE", "/api/schedule")


def local_week(now_local):
    monday = (now_local - timedelta(days=now_local.weekday())).replace(hour=0, minute=0, second=0, microsecond=0)
    return monday


def at(monday, day, hhmm):
    h, m = map(int, hhmm.split(":"))
    return monday + timedelta(days=DAYS.index(day), hours=h, minutes=m)


def due_local(spec, now_local):
    h, m = map(int, spec.due_time.split(":"))
    if spec.due_day == -1:
        day = now_local - timedelta(days=1)
        return day.replace(hour=h, minute=m, second=0, microsecond=0)
    return at(local_week(now_local), spec.due_day, spec.due_time)


def utc_iso(dt):
    return dt.astimezone(timezone.utc).strftime("%Y-%m-%dT%H:%M:00Z")


def build_week(api, now_local):
    api.call("PUT", "/api/settings/preferences", PREFS)
    course_ids = {}
    last = 0
    for c in COURSES:
        meetings = [{"day": d, "start": s, "end": e, "kind": "lecture"} for d, s, e in c.meetings]
        course, ticket = api.ticket("POST", "/api/courses",
                                    {"code": c.code, "name": c.name, "term": "Fall 2026", "meetings": meetings})
        course_ids[c.code] = course["id"]
        last = max(last, ticket)
    task_ids = {}
    for t in TASKS:
        task, ticket = api.ticket("POST", "/api/tasks", {
            "title": t.title, "courseId": course_ids[t.course], "type": "assignment",
            "dueAt": utc_iso(due_local(t, now_local)), "estimatedMinutes": t.minutes,
            "priority": t.priority, "status": t.status,
        })
        task_ids[t.key] = task["id"]
        last = max(last, ticket)
    # Background re-plans from the writes above must finish first, or one could overwrite the plan.
    wait_for_replan(api, last)
    return task_ids


def clock(hhmm):
    h, m = map(int, hhmm.split(":"))
    return f"{(h - 1) % 12 + 1}:{m:02d} {'AM' if h < 12 else 'PM'}"


def minutes(hhmm):
    h, m = map(int, hhmm.split(":"))
    return h * 60 + m


def move_problems(block, blocks, day, start, due_minute):
    """The planner rules (agent/Agent.cpp) that moving `block` to `day` `start` would break."""
    length = minutes(block["end"]) - minutes(block["start"])
    lo, hi = minutes(start), minutes(start) + length
    others = [b for b in blocks if b["day"] == day and b is not block]
    gap = PREFS["breakMinutes"]
    problems = set()
    if any(minutes(s) < hi and lo < minutes(e) for c in COURSES for d, s, e in c.meetings if d == day):
        problems.add("class")
    if not any(h["day"] == day and minutes(h["start"]) <= lo and hi <= minutes(h["end"]) for h in PREFS["studyHours"]):
        problems.add("study hours")
    if sum(minutes(b["end"]) - minutes(b["start"]) for b in others) + length > PREFS["maxStudyMinutesPerDay"]:
        problems.add("daily max")
    if not all(minutes(b["end"]) + gap <= lo or hi + gap <= minutes(b["start"]) for b in others):
        problems.add("break")
    if DAYS.index(day) * 1440 + hi > due_minute:
        problems.add("due")
    return problems


def planner_due_minute(spec, now_local):
    """Due time in minutes from local Monday, read the planner's way: overdue or later counts as Sunday's end."""
    due = due_local(spec, now_local)
    week = 7 * 1440
    offset = int((due - local_week(now_local)).total_seconds() // 60)
    return week if due < now_local or offset >= week else offset


def pick_move(blocks, task_ids, now_local, safe_after):
    """A block whose move onto the Friday lecture fails only because of the class, and a slot that works."""
    by_task = {v: k for k, v in task_ids.items()}
    specs = {t.key: t for t in TASKS}
    monday = local_week(now_local)
    taken = [(b["day"], b["start"]) for b in blocks]
    for key in MOVE_PREFERENCE:
        due = planner_due_minute(specs[key], now_local)
        for b in sorted(blocks, key=lambda b: b["startsAt"]):
            if by_task.get(b["assignmentId"]) != key or taken.count((b["day"], b["start"])) != 1:
                continue
            if at(monday, b["day"], b["start"]) < safe_after:
                continue
            if move_problems(b, blocks, *MOVE_TARGET, due) != {"class"}:
                continue
            return key, b, free_slot(b, blocks, due, monday, safe_after)
    return None


def free_slot(block, blocks, due, monday, safe_after):
    """The earliest slot from Friday 1:30 PM on (then later days), clear of where the block is now,
    where it fits every rule."""
    first = DAYS.index(MOVE_TARGET[0])
    length = minutes(block["end"]) - minutes(block["start"])
    for day in DAYS[first:]:
        begin = minutes(MOVE_TARGET[1]) if day == MOVE_TARGET[0] else 0
        for m in range(begin, 1440, 15):
            hhmm = f"{m // 60:02d}:{m % 60:02d}"
            if day == block["day"] and m < minutes(block["end"]) and minutes(block["start"]) < m + length:
                continue
            if at(monday, day, hhmm) >= safe_after and not move_problems(block, blocks, day, hhmm, due):
                return day, hhmm
    return None


def cue_card(api_base, now_local, plan, move):
    by_key = {t.key: t for t in TASKS}
    lines = [
        "# Cramberry demo cue card",
        "",
        f"Built {now_local.strftime('%a %b %-d, %Y %-I:%M %p')} US Central against {api_base}.",
        "Block times change on every reset, so use the card from the latest run.",
        "",
        "Sign in as student@cramberry.test / Cramberry123 (Sam Rivera).",
        "",
        "## This week's plan",
        "",
    ]
    lines += [f"- {DAY_NAMES[DAYS.index(b['day'])]} {clock(b['start'])}-{clock(b['end'])}: {b['title']}"
              for b in plan]
    lines += ["", "## Beats, in this order", ""]
    beats = [("Dashboard. Point out the overdue PHYS 2325 Lab report 5, Homework 7 in progress, "
              "and the plan around the class times.", None),
             ("Plain question. Type:", "What should I work on tonight?")]
    if move:
        key, b, slot = move
        day = DAY_NAMES[DAYS.index(b["day"])]
        beats.append(("Failure beat. Do it before any replan, which would move this block. Type:",
                      f"Move my {by_key[key].short} block on {day} at {clock(b['start'])} "
                      f"to Friday at {clock(MOVE_TARGET[1])}"))
        if slot:
            beats.append(("It refuses because Friday 1:00-2:15 PM is the CS 3354 lecture. Give it a time that "
                          "fits every rule. (Only if its reply names a specific time, say \"Yes, do that.\" "
                          "instead. In testing it offered no time and asked again.) Type:",
                          f"Move it to {DAY_NAMES[DAYS.index(slot[0])]} at {clock(slot[1])}"))
    else:
        beats.append(("Failure beat skipped: no block in this plan can be moved onto the Friday lecture "
                      "cleanly. Rerun the reset.", None))
    beats += [
        ("Agent beat: watch the steps appear. Type:",
         "I have a CS 3354 quiz Friday at 10am, about 2h prep. Add it and replan my week"),
        ("Mark done. Type:", "Mark Physics Homework 7 done"),
        ("Sharing. Sign out, sign in as friend@cramberry.test / Cramberry123 (Jordan Park), "
         "open Shared with me to see Sam's week.", None),
        ("Upload syllabus. Back as Sam: Schedule > Create Schedule > Upload Syllabus, course CS 3354, "
         f"file {DEMO_DIR / 'CS3354_syllabus.txt'}. It finds 4 deadlines (Dec 7, 9, 11, 14).", None),
    ]
    for i, (say, text) in enumerate(beats, 1):
        lines.append(f"{i}. {say}" + (f"\n\n   > {text}\n" if text else ""))
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--api", default="http://127.0.0.1:8080", help="backend base URL")
    args = parser.parse_args()
    started = time.time()

    health = Api(args.api).call("GET", "/api/health")
    if not health.get("database"):
        sys.exit(f"Backend at {args.api} can't reach its database: {health}")

    friend = sign_in(args.api, FRIEND)
    sam = sign_in(args.api, SAM)
    wipe(sam, FRIEND["email"])
    now_local = datetime.now(LOCAL)
    task_ids = build_week(sam, now_local)

    gen = sam.call("POST", "/api/agent/generate")
    schedule = sam.call("GET", "/api/schedule")
    now_utc = utc_iso(datetime.now(timezone.utc))
    plan = sorted(schedule["blocks"], key=lambda b: b["startsAt"])
    ahead = [b for b in plan if b["startsAt"] > now_utc]
    if not ahead:
        sys.exit("The generated plan has no blocks after now")
    if len(plan) != len(gen["schedule"]):
        sys.exit("A background re-plan replaced the generated plan; rerun the reset")

    sam.call("POST", "/api/schedule/shares", {"email": FRIEND["email"]})
    shared = friend.call("GET", "/api/schedule/shared-with-me")["shares"]
    if not any(s.get("ownerName") == SAM["name"] for s in shared):
        sys.exit("Jordan can't see Sam's shared schedule")

    dash = sam.call("GET", "/api/dashboard")
    overdue = [t["title"] for t in dash["overdue"]]
    if overdue != ["PHYS 2325 Lab report 5"]:
        sys.exit(f"Dashboard overdue list is {overdue}, expected only the lab report")

    safe_after = max(datetime.now(LOCAL) + timedelta(minutes=30), at(local_week(now_local), *DEMO_SAFE_AFTER))
    move = pick_move(plan, task_ids, now_local, safe_after)
    card = cue_card(args.api, now_local, plan, move)
    (DEMO_DIR / "CUE_CARD.md").write_text(card)

    print(f"Reset done in {time.time() - started:.1f}s: {len(COURSES)} courses, {len(TASKS)} tasks, "
          f"{len(plan)} study blocks ({len(ahead)} ahead) from engine {gen['engine']}"
          + (f", warnings {gen['warnings']}" if gen["warnings"] else "") + ".")
    print(f"Cue card written to {DEMO_DIR / 'CUE_CARD.md'}\n")
    print(card)


if __name__ == "__main__":
    try:
        main()
    except ApiError as e:
        sys.exit(f"API error: {e}")
    except urllib.error.URLError as e:
        sys.exit(f"Can't reach the backend: {e.reason}")
