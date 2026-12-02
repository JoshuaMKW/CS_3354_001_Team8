# Demo reset

`reset_demo.py` puts the demo account back into a believable student's week and writes a cue card of lines to type in the demo.

Start the backend, then run from the repo root:

```bash
python3 demo/reset_demo.py                                # backend on http://127.0.0.1:8080
python3 demo/reset_demo.py --api http://127.0.0.1:8095    # any other backend
```

It needs only Python 3 and talks to the backend over its HTTP API. A run takes about 20-30 seconds, most of it the AI planner.

What it does, every run:

- Signs in as `student@cramberry.test` and names it Claude Shannon (US Central, UTC-6).
- Deletes Claude's tasks, courses and schedule, and any share that isn't with Jordan.
- Saves study hours (weekdays 12:00-22:00, weekends 10:00-18:00, 240 min a day, 60-min sessions, 15-min breaks).
- Adds four courses with class times and five tasks. Due dates are computed from today, so one task is always overdue.
- Generates this week's plan and checks that it has blocks still ahead.
- Creates `friend@cramberry.test` (Jordan Park) if missing and shares Claude's schedule with it.
- Prints the cue card and saves it to `demo/CUE_CARD.md` (git-ignored).

Rerun it right before the demo. Block times change on every run and the cue card's lines name real blocks, so use the card from the latest run. Do the failure beat before any beat that replans the week.

For the Upload Syllabus beat, use `demo/CS3354_syllabus.txt`. The page finds four deadlines in it (Dec 7, 9, 11 and 14, 2026).

The API has no way to delete notifications or generation history, so those build up across runs.
