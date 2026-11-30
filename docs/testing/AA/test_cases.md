# Software Testing: Functional and Non-Functional Test Cases (AA)

**Project:** Cramberry (Group 8)
**Test author:** Ahnaf Adib (AA)
**Use cases covered:** UC-10 Process Scheduling Request, UC-11 Save/Retrieve Student Data, UC-12 Validate AI Response
**Requirements covered:** the backend receives and validates tasks, deadlines and study preferences; the backend saves, reads and updates student data in Supabase; the backend checks the AI's schedule and saves it only if it is valid; 95% of API requests finish within 2 seconds, not counting AI; students can't reach each other's data.

IDs follow the team's `TC-<use case>-<n>` scheme. The tests below run against the live application. Each test case has the fields from the assignment: test case ID, purpose/scenario, preconditions, inputs and system conditions, test data, steps, expected result, creator, actual result and Pass/Fail/Not Run.

## Assignment 5: Tests Against the Running Application

These tests run against the real application: `cramberry_server` connected to Supabase, with Claude Haiku 5.5 generating schedules through OpenRouter. They call the HTTP API the same way the frontend does, then check the rows in Supabase directly. Every test uses the one test account (`student@cramberry.test`), whose data is cleared before each test, so no real data is touched and no extra users are left behind. TC-NFR19-02 needs a second student to try to reach the first one's data, so it creates a temporary one and deletes it when the test ends.

**Script:** [`backend/tests/live/aa_live_tests.py`](../../../backend/tests/live/aa_live_tests.py)
**Results:** [`results.txt`](results.txt)

### Test environment

| Item | Value |
| :--- | :--- |
| Date | Fri 27 Nov 2026, 17:53 UTC (11:53 AM for the test students, who are on UTC−6) |
| Machine | MacBook, Apple M5, macOS 27.0.1 |
| Server | `cramberry_server` Debug build on `http://127.0.0.1:8080`, `CRAMBERRY_AUTO_REPLAN=0` so task edits don't start background re-plans during a test |
| Database | Supabase hosted PostgreSQL, direct connection (`db.<project>.supabase.co:5432`) |
| AI | `anthropic/claude-haiku-5.5` through OpenRouter, reasoning off, 10 s timeout |
| Failure server (TC-12-03 only) | A second copy on port 8091 with `OPENROUTER_MODEL=anthropic/no-such-model`, so every AI call fails |
| Client | Python 3 `urllib`, one request at a time; `psycopg` for the database checks |

Study preferences used by every test that needs them: Mon–Fri 16:00–21:00, Sat–Sun 10:00–14:00, personal time Sat 12:00–13:00, 60 min sessions, 15 min breaks, at most 180 min a day.

To run them:

```bash
cd backend
set -a; source .env; set +a
./out/build/cramberry_server &                                    # main server
CRAMBERRY_PORT=8091 OPENROUTER_MODEL=anthropic/no-such-model ./out/build/cramberry_server &
pip install "psycopg[binary]"
BASE_BAD_AI=http://127.0.0.1:8091 python3 tests/live/aa_live_tests.py
```

### Result summary

| Test case | Type | Requirement | Result |
| :--- | :--- | :--- | :--- |
| TC-10-02 Valid Scheduling Request Is Planned | Functional | The backend receives and validates tasks, deadlines and study preferences | **Pass** |
| TC-10-03 Invalid Input Is Rejected | Functional | The backend receives and validates tasks, deadlines and study preferences | **Pass** |
| TC-10-04 Request Without Preferences Is Refused | Functional | The backend receives and validates tasks, deadlines and study preferences | **Pass** |
| TC-11-02 Data Is Saved, Updated and Read Back | Functional | The backend saves, reads and updates student data in Supabase | **Pass** |
| TC-12-02 AI Schedule Is Validated and Saved | Functional | The backend checks the AI's schedule and saves it only if it is valid | **Pass** |
| TC-12-03 AI Failure Falls Back to a Valid Plan | Functional | The backend checks the AI's schedule and saves it only if it is valid; an AI failure doesn't stop students viewing or editing saved schedules | **Pass** |
| TC-NFR18-02 API Response Time on Supabase | Non-functional | 95% of API requests finish within 2 seconds, not counting AI | **Pass** |
| TC-NFR19-02 Students Can't Reach Each Other's Data | Non-functional | Students can't reach each other's data | **Pass** |

**8 run, 8 Pass, 0 Fail, 0 Not Run.**

### Functional test cases

#### TC-10-02: Valid Scheduling Request Is Planned

| Field | Value |
| :--- | :--- |
| **Purpose / scenario** | Successful flow. A student with preferences and tasks asks for a plan, and the AI makes it. |
| **Requirement** | The backend receives and validates tasks, deadlines and study preferences |
| **Preconditions** | Student registered and signed in; preferences saved. |
| **Inputs and system conditions** | `POST /api/agent/generate` with an empty body. |
| **Test data** | Task 1 "CS 3354 Assignment 5 report", assignment, due in 2 days at 23:59 UTC, 180 min, priority 1. Task 2 "MATH 2418 Exam 3", exam, due in 4 days, 120 min, priority 2. |
| **Steps** | 1. Save preferences. 2. Create both tasks. 3. Call generate. 4. Check the response. |
| **Expected result** | **200**; `engine` is `claude-haiku-5.5` (the AI, not the fallback); `warnings` empty; both tasks have at least one block; finishes within 10 s. |
| **Created by** | Ahnaf Adib (AA) |
| **Actual result** | 200, engine `claude-haiku-5.5`, 5 blocks, no warnings, **3,184 ms**. |
| **Status** | **Pass** |

#### TC-10-03: Invalid Input Is Rejected

| Field | Value |
| :--- | :--- |
| **Purpose / scenario** | Invalid input. Bad task data never reaches the planner or the database. |
| **Requirement** | The backend receives and validates tasks, deadlines and study preferences |
| **Preconditions** | Student registered and signed in, no tasks. |
| **Inputs and system conditions** | `POST /api/tasks` five times with bad data; `POST /api/agent/generate` with a bad day. |
| **Test data** | (a) no title; (b) `dueAt` "next friday"; (c) `estimatedMinutes` 0; (d) `priority` 5; (e) `type` "party"; (f) generate with `{"day": "Funday"}`. |
| **Steps** | 1. Send each request. 2. List tasks. 3. Count the student's rows in Supabase `tasks`. |
| **Expected result** | Every request returns **400** with a message saying what's wrong. 0 tasks through the API and 0 rows in Supabase. |
| **Created by** | Ahnaf Adib (AA) |
| **Actual result** | (a) 400 "Enter a title"; (b) 400 "dueAt must be a UTC date/time like 2026-12-01T23:59:00Z"; (c) 400 "Estimated time must be between 1 minute and 7 days"; (d) 400 "Priority must be 1 (high), 2 (medium) or 3 (low)"; (e) 400 "type must be assignment, exam, study or other"; (f) 400 "day must be Mon, Tue, ... or Sun". 0 tasks, 0 rows. |
| **Status** | **Pass** |

#### TC-10-04: Request Without Preferences Is Refused

| Field | Value |
| :--- | :--- |
| **Purpose / scenario** | Alternative flow. The student hasn't set study preferences, so there's nothing to plan around. |
| **Requirement** | The backend receives and validates tasks, deadlines and study preferences |
| **Preconditions** | Student registered and signed in; no preferences saved. |
| **Inputs and system conditions** | `POST /api/agent/generate`. |
| **Test data** | One task, "HIST 1301 Essay", due in 3 days. |
| **Steps** | 1. Create the task. 2. Call generate. 3. Count the student's rows in Supabase `study_blocks`. |
| **Expected result** | **422**, message tells the student to set preferences first; no schedule saved. |
| **Created by** | Ahnaf Adib (AA) |
| **Actual result** | 422 "Set your study preferences before generating a schedule"; 0 rows in `study_blocks`. |
| **Status** | **Pass** |

#### TC-11-02: Data Is Saved, Updated and Read Back

| Field | Value |
| :--- | :--- |
| **Purpose / scenario** | Successful flow. A student's changes are stored in Supabase and come back unchanged. |
| **Requirement** | The backend saves, reads and updates student data in Supabase |
| **Preconditions** | Student registered and signed in. |
| **Inputs and system conditions** | `PUT /api/settings/preferences`, `POST /api/tasks`, `PATCH /api/tasks/{id}`, `PUT /api/tasks/{id}/status`, `GET /api/tasks/{id}`, `GET /api/settings/preferences`. |
| **Test data** | New task "CS 3354 Project demo", due in 5 days, 90 min, priority 2. Changes: 150 min, priority 1, notes "practice the demo twice", status IN_PROGRESS. |
| **Steps** | 1. Save preferences. 2. Create the task. 3. Change it. 4. Set its status. 5. Read it through the API. 6. Read the row in Supabase. 7. Read preferences. |
| **Expected result** | 200, 201, 200, 200, 200. The API and the Supabase row both show 150 min, priority 1, IN_PROGRESS, the new notes and the original title. Preferences come back `saved: true` with the values sent. |
| **Created by** | Ahnaf Adib (AA) |
| **Actual result** | All status codes as expected. API: 150 min, priority 1, IN_PROGRESS. Supabase row: ("CS 3354 Project demo", 150, 1, "IN_PROGRESS", "practice the demo twice"). Preferences saved, 60 min sessions, 180 min/day. |
| **Status** | **Pass** |

#### TC-12-02: AI Schedule Is Validated and Saved

| Field | Value |
| :--- | :--- |
| **Purpose / scenario** | Successful flow. Only an AI schedule that passes every check is stored. The test re-checks the saved schedule itself instead of trusting the server's validator. |
| **Requirement** | The backend checks the AI's schedule and saves it only if it is valid |
| **Preconditions** | TC-10-02 has just generated a plan. |
| **Inputs and system conditions** | `GET /api/schedule`; Supabase `study_blocks` and `generation_runs`. |
| **Test data** | The plan from TC-10-02. |
| **Steps** | 1. Read the saved schedule. 2. Check every block: inside study hours, clear of personal time, no longer than a session, at most 180 min a day, at least 15 min between blocks, before its task's deadline, **not in the past**, and every task has a block. 3. Count `study_blocks` rows. 4. Read the latest `generation_runs` row. |
| **Expected result** | Saved schedule equals the returned plan; no rule broken; rows in Supabase equal the blocks returned; the latest run is a successful `claude-haiku-5.5` run. |
| **Created by** | Ahnaf Adib (AA) |
| **Actual result** | 5 blocks, all ahead of now: Fri 16:00–17:00, 17:15–18:15 and 18:30–19:30 for the report; Sat 10:00–11:00 and 11:15–12:00 for the exam, ending when personal time starts. No rule broken; 5 rows in `study_blocks`; latest run `claude-haiku-5.5`, ok. |
| **Status** | **Pass** |

#### TC-12-03: AI Failure Falls Back to a Valid Plan

| Field | Value |
| :--- | :--- |
| **Purpose / scenario** | Invalid AI response. The AI call fails, and the student still gets a valid plan from the local planner. |
| **Requirement** | The backend checks the AI's schedule and saves it only if it is valid; an AI failure doesn't stop students viewing or editing saved schedules |
| **Preconditions** | The failure server (port 8091) is running with a model name OpenRouter doesn't know. |
| **Inputs and system conditions** | `POST /api/agent/generate`, `GET /api/agent/runs`, `GET /api/schedule` on the failure server. |
| **Test data** | One task, "PHYS 2325 Lab report", due in 3 days, 120 min. |
| **Steps** | 1. Save preferences and the task. 2. Call generate. 3. Read the runs log. 4. Re-check the saved schedule as in TC-12-02. |
| **Expected result** | **200** with `engine` "local"; a warning names the AI error; every AI attempt in the log failed and each one has a matching successful local run; the saved schedule breaks no rule. |
| **Created by** | Ahnaf Adib (AA) |
| **Actual result** | 200, engine `local`, warning "OpenRouter returned HTTP 400". Runs log: 2 failed `no-such-model` attempts and 2 successful local runs (saving preferences also starts a background re-plan, so there were two generations). 2 blocks saved, no rule broken. 1,200 ms. |
| **Status** | **Pass** |

### Non-functional test cases

#### TC-NFR18-02: API Response Time on Supabase

| Field | Value |
| :--- | :--- |
| **Purpose / scenario** | Measure how long standard backend requests take on the real server and database. |
| **Requirement** | At least 95% of standard backend API requests complete within 2 seconds, excluding AI generation. |
| **Acceptance criterion** | p95 of 500 requests **< 2,000 ms**, at least 95% under 2 s, no failures. |
| **Preconditions** | One student with preferences and 20 tasks. |
| **Inputs and system conditions** | 500 requests, one at a time, rotating through `GET /api/tasks`, `GET /api/tasks/{id}`, `PATCH /api/tasks/{id}`, `GET /api/settings/preferences`, `GET /api/schedule`, `GET /api/dashboard`. Each is timed from send to full response on the client. |
| **Created by** | Ahnaf Adib (AA) |
| **Actual result** | p50 **238.9 ms**, p95 **498.5 ms**, max 716.7 ms; 100% under 2 s; 0 failures. |
| **Status** | **Pass** |

Per endpoint (ms):

| Endpoint | p50 | p95 | Max |
| :--- | ---: | ---: | ---: |
| `GET /api/tasks` | 162.4 | 230.7 | 329.6 |
| `GET /api/tasks/{id}` | 160.0 | 249.6 | 346.6 |
| `PATCH /api/tasks/{id}` | 363.2 | 472.3 | 517.5 |
| `GET /api/settings/preferences` | 162.4 | 255.6 | 410.5 |
| `GET /api/schedule` | 284.9 | 371.2 | 505.2 |
| `GET /api/dashboard` | 447.4 | 604.2 | 716.7 |

Nearly all of this time is the round trip between the laptop and Supabase: each database query is a network call. Endpoints that run more queries (`PATCH`, the dashboard) take longer. A server hosted in the same region as the database would be faster.

AI generation is excluded from the 2-second requirement. For reference, TC-10-02 took 3,184 ms, and 10 back-to-back generations took 2,913–3,455 ms. All 10 were accepted from the AI, against the requirement that a schedule is generated within 10 seconds.

#### TC-NFR19-02: Students Can't Reach Each Other's Data

| Field | Value |
| :--- | :--- |
| **Purpose / scenario** | Student B tries to read and change student A's data through every route that takes an ID. |
| **Requirement** | Database operations prevent unauthorized access to other students' information. |
| **Acceptance criterion** | **100%** of cross-student attempts refused; A's data unchanged in Supabase. |
| **Preconditions** | Students A and B registered. A has a course "CS 3354" and a task "A's private essay" in it. |
| **Inputs and system conditions** | As B: `GET`, `PATCH`, `PUT …/status` and `DELETE` on A's task; `PATCH` A's course; `POST` a task under A's course. With no token; with a made-up token; with A's token after logging out. |
| **Steps** | 1. Send each request. 2. List B's tasks. 3. Compare A's task row in Supabase before and after. 4. Count B's rows. |
| **Expected result** | 404 for A's task and course (the API doesn't reveal that they exist), 400 for the foreign course, 401 for the three bad tokens. B's list is empty, A's row is unchanged and B has no rows. |
| **Created by** | Ahnaf Adib (AA) |
| **Actual result** | GET/PATCH/status/DELETE of A's task: 404, 404, 404, 404. PATCH A's course: 404. Task under A's course: 400. No token, made-up token, logged-out token: 401, 401, 401. B's list empty; A's row unchanged; B has 0 rows. |
| **Status** | **Pass** |

### Defects found during testing (fixed)

| ID | Found by | Problem | Fix | Verified by |
| :--- | :--- | :--- | :--- | :--- |
| DEF-AA-01 | TC-12-02, TC-12-03 | Plans always covered the whole Monday–Sunday week, so on Friday most study blocks were on days that had already passed. Neither the AI prompt nor the validator knew the current time, and the local planner had the same problem. | `remainingStudyHours()` (`agent/Planning.cpp`) removes study hours before now and starts a range that's in progress at the next 5-minute mark. The AI, the validator and the local planner all use these hours. When no hours are left this week, generate returns 422 "None of your study hours are left this week." | Unit tests `Planning.RemainingStudyHoursDropThePast`, `AgentTest.NeverSchedulesStudyTimeThatHasPassed`, `AgentTest.SaysSoWhenNoStudyHoursAreLeftThisWeek`; all 8 live tests pass |
| DEF-AA-02 | Retest of TC-12-02 | With only Fri–Sun left, Claude Haiku broke the rules in **4 of 5** generations: blocks with no gap between them, blocks that ended before they started, and 240 min on a day limited to 180. Those plans fell back to the local planner. A stricter prompt made it worse: 10 of 10 rejected. | The server now works out the valid study slots itself (`GeminiClient::studySlots`): one session each, spaced by the break, clear of personal time and within the daily maximum. The AI picks slots and assigns tasks to them instead of computing times. | Unit test `Gemini.SlotsAreSessionsSpacedByBreaksAroundPersonalTime`; 10 of 10 generations accepted from the AI (2.9–3.5 s each); all 8 live tests pass |

### Unresolved defect

- **DEF-AA-03:** when the AI call fails, the first warning reads "AI or schedule storage is currently unavailable; saved plan was not intentionally replaced", even though a valid fallback plan was saved. The second warning gives the real cause. The schedule itself is correct; only the wording is misleading.

---

## Requirements Traceability Matrix (AA rows)

### Functional RTM

| Requirement | Use case ID | Test case IDs |
| :--- | :--- | :--- |
| Backend API routes receive and validate student tasks, deadlines and scheduling preferences. | UC-10 | TC-10-02, TC-10-03, TC-10-04 |
| Store, retrieve and update student schedules, assignments and preferences using Supabase. | UC-11 | TC-11-02 |
| Validate AI-generated responses, handle invalid outputs and save processed schedules to the database. | UC-12 | TC-12-02, TC-12-03 |

### Non-Functional RTM

| Requirement | Feature / system scope | Related use cases | Test case IDs |
| :--- | :--- | :--- | :--- |
| ≥ 95% of standard backend API requests complete within 2 s, excluding AI generation. | Backend API System (all routes) | UC-10, UC-11, UC-12 | TC-NFR18-02 |
| Database operations prevent access to other students' data and keep data consistent if an operation fails. | Database layer / Backend API System | UC-10, UC-11 | TC-NFR19-02 |

---

## Known Limitations

1. TC-NFR18-02 was measured from a laptop to the hosted Supabase database, so most of each response time is network round trip.
2. DEF-AA-03 above.
