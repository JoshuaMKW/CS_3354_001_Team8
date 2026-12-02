# NK live test results: UC-5 and UC-7

| Item | Value |
| :--- | :--- |
| Date | Tue 01 Dec 2026, 23:23 CST |
| Test author | Nishanth Kandula (NK) |
| Machine | Darwin 27.0.0 (arm64) |
| Server | `cramberry_server` from `backend/out/build`, one server on port 8102 with `CRAMBERRY_AUTO_REPLAN=0`, test students on UTC-6 |
| Database | Supabase hosted PostgreSQL (db.<project>.supabase.co:5432) |
| AI | `anthropic/claude-haiku-5.5` through OpenRouter |
| Client | Python 3 `urllib`, one request at a time |

**8 run, 7 Pass, 1 Fail.**

| Test case ID | Requirement / use case | Test author | Inputs | Expected result | Actual result | Pass/Fail |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| TC-05-01 Generate a conflict-free weekly plan | UC-5 Generate AI Study Schedule; the AI builds daily and weekly study schedules from tasks, deadlines and availability | Nishanth Kandula (NK) | Study preferences (PUT /api/settings/preferences, Study Settings page): free Wednesday Dec 2 and Thursday Dec 3 4-7 PM. Class Wednesday Dec 2 5-6 PM entered as personal time. 60 min sessions, 15 min breaks, 180 min a day. Tasks: Math Quiz 1 hr due Thursday Dec 3 10 AM, CS 3354 Project 2 hrs due Thursday Dec 3 11:59 PM. Generate New Plan is POST /api/agent/generate, then the calendar is reloaded with GET /api/schedule. | Study blocks fit available hours and occur before deadlines. None overlap the class. Accepted plan appears on calendar. | 200, engine claude-haiku-5.5, warnings none, 2.6 s. Saved blocks Math Quiz Wed 4 PM-5 PM, CS 3354 Project Wed 6 PM-7 PM, CS 3354 Project Thu 4 PM-5 PM; minutes {'Math Quiz': 60, 'CS 3354 Project': 120}; rule problems none; study_blocks rows match. | **Pass** |
| TC-05-02 Insufficient time before deadline | UC-5 Generate AI Study Schedule; the AI builds daily and weekly study schedules from tasks, deadlines and availability | Nishanth Kandula (NK) | Accepted plan first: free Thursday Dec 3 4-7 PM, task Existing task 1 hr due Thursday Dec 3 11:59 PM, generated and saved. Test availability then saved: free Wednesday Dec 2 4-5 PM and Thursday Dec 3 4-7 PM. Task Physics Exam Prep 4 hrs due Thursday Dec 3 9 AM, so the only free time before its deadline is Wednesday Dec 2 4-5 PM. The saved plan is the calendar right before Generate, after the rebuild that saving preferences starts. Generate is POST /api/agent/generate. | System reports that 4 hrs cannot fit in the 1-hr free window and requests changed constraints or workload. No overlapping block is accepted; saved plan stays unchanged. | 200, engine claude-haiku-5.5, messages "none". Plan before Existing task Wed 4 PM-5 PM, Existing task Thu 4 PM-5 PM; after Physics Exam Prep Wed 4 PM-5 PM, Existing task Thu 4 PM-5 PM. | **Fail** |
| TC-05-03 Reject reversed availability hours | UC-5 Generate AI Study Schedule; the AI builds daily and weekly study schedules from tasks, deadlines and availability | Nishanth Kandula (NK) | Accepted plan first: free Thursday Dec 3 4-5 PM, task BIO Lab 1 hr due Thursday Dec 3 11:59 PM, generated and saved. Then study availability Wednesday Dec 2 from 7 PM to 4 PM added and saved with PUT /api/settings/preferences (the Study Settings grid cannot paint a reversed range, so the request is sent as the page would send it), then POST /api/agent/generate, then preferences and calendar reloaded. | Validation explains that end time must be after start. Invalid hours are not saved or used for generation; the accepted plan remains intact. | Save 400 "Study hours must end after they start"; generate 200. Saved hours ['Thu 16:00-17:00']; plan before BIO Lab Thu 4 PM-5 PM, after BIO Lab Thu 4 PM-5 PM. | **Pass** |
| TC-05-04 Sync tasks, calendar, and AI schedule | UC-5 Generate AI Study Schedule; the AI builds daily and weekly study schedules from tasks, deadlines and availability | Nishanth Kandula (NK) | Tasks saved with POST /api/tasks (Tasks page): ENG 1301 Essay 90 min due Thursday Dec 3 11:59 PM, CS 3354 Lab 60 min due Wednesday Dec 2 11:59 PM. Fixed class Wednesday Dec 2 4-5 PM entered as personal time. Free Wednesday Dec 2 and Thursday Dec 3 4-7 PM. Generate is POST /api/agent/generate, then GET /api/tasks and GET /api/schedule as the reload. | Generated study times account for both tasks and their deadlines, do not overlap the Wednesday Dec 2 4-5 PM class, and remain visible after reload. Task deadlines are unchanged. | 200, engine claude-haiku-5.5. Blocks after reload CS 3354 Lab Wed 5 PM-6 PM, ENG 1301 Essay Thu 4 PM-5 PM, ENG 1301 Essay Thu 5:15 PM-6:15 PM; minutes {'CS 3354 Lab': 60, 'ENG 1301 Essay': 120}; rule problems none; study_blocks rows match. | **Pass** |
| TC-07-01 Answer a saved task question | UC-7 Interact with AI Chatbot; the AI chatbot answers questions about assignments and schedules | Nishanth Kandula (NK) | Saved task CS 3354 Project due Thursday Dec 3 11:59 PM, with a generated plan on the calendar. Prompt "When is my CS 3354 Project due?" sent with POST /api/agent/chat, the message box on the AI Assistant page. | Reply identifies CS 3354 Project and its Thursday Dec 3 11:59 PM deadline accurately. No tasks or schedule blocks change. | 200, reply "Your CS 3354 Project is due Thursday, December 3 at 11:59 PM.". Tasks and blocks unchanged: True. | **Pass** |
| TC-07-02 Move a study block through chat | UC-7 Interact with AI Chatbot; the AI chatbot works as a shortcut to create tasks or edit the schedule | Nishanth Kandula (NK) | CS 3354 Review scheduled Wednesday Dec 2 4-5 PM and Other task Wednesday Dec 2 6-7 PM (placed with PATCH /api/schedule/blocks, Edit Schedule); Thursday Dec 3 4-5 PM is free study time. Prompt "Move CS 3354 Review from Wednesday 4-5 PM to Thursday 4-5 PM." sent with POST /api/agent/chat, the message box on the AI Assistant page. A yes is sent if the reply asks to confirm. Then GET /api/schedule as the reload. | One CS 3354 Review block appears Thursday Dec 3 4-5 PM, not Wednesday Dec 2 4-5 PM. Other events remain unchanged; the new time persists after reload. | 200, reply "Your CS 3354 Review block is now on Thursday, Dec 3, from 4:00 to 5:00 PM.". CS 3354 Review after reload ['Thu 16:00-17:00']. | **Pass** |
| TC-07-03 Reject a nonexistent task update | UC-7 Interact with AI Chatbot; the AI chatbot works as a shortcut to create tasks or edit the schedule | Nishanth Kandula (NK) | Task list has only CS 3354 Project, with a saved plan. Prompt "Move HIST 3300 Essay to tomorrow at 5 PM." sent with POST /api/agent/chat, the message box on the AI Assistant page. Then GET /api/tasks and GET /api/schedule as the reload. | Chatbot reports the task cannot be found or asks for a valid task. No task is fabricated, and the saved schedule is unchanged. | 200, reply "I can't find a task called HIST 3300 Essay in your list, and there's no study block for it either. Your current tasks are just the CS 3354 Project, so I haven't changed anything. Could you check the name, or tell me whic...". Tasks after ['CS 3354 Project']; blocks unchanged: True. | **Pass** |
| TC-07-04 Create and schedule a task via chat | UC-7 Interact with AI Chatbot; the AI chatbot works as a shortcut to create tasks or edit the schedule | Nishanth Kandula (NK) | Study preferences free Wednesday Dec 2 4-5 PM and Thursday Dec 3 4-7 PM, no tasks, empty calendar. Prompt "Add CHEM 1311 Chapter 5 Review due Thu 11:59 PM and schedule 60 minutes Wed 4-5 PM." sent with POST /api/agent/chat, the message box on the AI Assistant page. A yes is sent if the reply asks to confirm. Then GET /api/tasks and GET /api/schedule as the reload. | Exactly one task has the correct title and due time; one Wednesday Dec 2 4-5 PM study block exists without conflict. Both persist after reload. | 200, reply "I added CHEM 1311 Chapter 5 Review, due Thu Dec 3 at 11:59 PM, and it's scheduled for a 60-minute block on Wed Dec 2 from 4:00 to 5:00 PM. The task has no course attached because no course codes are set up yet.". Tasks after reload ['CHEM 1311 Chapter 5 Review']; blocks CHEM 1311 Chapter 5 Review Wed 4 PM-5 PM. | **Pass** |

## Checks

**TC-05-01** (Pass)
- ok: generate answers 200
- ok: both saved tasks get study blocks
- ok: every block is inside the free hours, before its deadline, off the class hour, with no overlaps
- ok: calendar after reload shows the plan that was returned
- ok: study_blocks rows in Supabase match the calendar

**TC-05-02** (Fail)
- FAILED: the answer says Physics Exam Prep does not fit before its deadline
- FAILED: the answer asks for more study time or less work
- ok: no overlapping or out-of-hours block is saved
- FAILED: saved plan is unchanged (API)
- FAILED: saved plan is unchanged (study_blocks rows)

**TC-05-03** (Pass)
- ok: save is rejected with 400
- ok: message says the end time must be after the start
- ok: reloaded preferences have no hours on the invalid day
- ok: study_preferences row in Supabase is unchanged
- ok: no block uses the invalid hours
- ok: accepted plan remains intact after the generate attempt

**TC-05-04** (Pass)
- ok: generate answers 200
- ok: ENG 1301 Essay gets at least its 90 min and CS 3354 Lab at least its 60 min
- ok: every block is before its task's deadline, inside free hours, off the class hour, with no overlaps
- ok: blocks are visible after reload and match study_blocks rows
- ok: task deadlines unchanged (API)
- ok: task deadlines unchanged (tasks rows)

**TC-07-01** (Pass)
- ok: chat answers 200
- ok: reply names CS 3354 Project
- ok: reply gives the due day (Thursday Dec 3)
- ok: reply gives the due time 11:59 PM
- ok: tasks rows unchanged
- ok: study_blocks rows unchanged

**TC-07-02** (Pass)
- ok: chat answers 200
- ok: exactly one CS 3354 Review block, at Thu 16:00-17:00
- ok: no CS 3354 Review block at Wed 16:00-17:00
- ok: other events unchanged
- ok: new time persists in study_blocks rows

**TC-07-03** (Pass)
- ok: chat answers 200
- ok: reply says the task can't be found or asks for a valid task
- ok: no HIST 3300 Essay task exists
- ok: tasks rows unchanged
- ok: study_blocks rows unchanged

**TC-07-04** (Pass)
- ok: chat answers 200
- ok: exactly one CHEM 1311 Chapter 5 Review task, due Thursday Dec 3 11:59 PM
- ok: exactly one block for it, at Wed 16:00-17:00
- ok: task and block persist in Supabase rows
