# KT live test results: UC-8 and UC-9

| Item | Value |
| :--- | :--- |
| Date | Sun 29 Nov 2026, 21:37 CST |
| Tester | Ahnaf Adib (AA) |
| Test author | Kevin Tran (KT) |
| Machine | Darwin 27.0.0 (arm64) |
| Server | `cramberry_server` from `backend/out/build`, port 8103, plus port 8113 for TC-08-04 with its database connection through a local relay that the test cuts. Both with `CRAMBERRY_AUTO_REPLAN=0`, students on UTC offset 0 |
| Database | Supabase hosted PostgreSQL (db.<project>.supabase.co:5432) |
| AI | `anthropic/claude-haiku-5.5` through OpenRouter |
| Client | Python 3 `urllib`, one request at a time |

**10 run, 10 Pass, 0 Fail.**

| Test case ID | Requirement / use case | Test author | Tester | Inputs | Expected result | Actual result | Pass/Fail |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| TC-08-01 Exports a populated schedule | UC-8 Export Schedule. Add function to download or export schedule as a file | Kevin Tran (KT) | Ahnaf Adib (AA) | Owner with study hours Mon 30 Nov 18:00 to 19:00 UTC, task "Essay" due 2026-12-03T03:37:00Z, 60 min. Schedule generated, then GET /api/schedule/export.ics, the call the Schedule page's export button makes. | Export succeeds. The file has BEGIN:VCALENDAR, a DTSTART at the block's start time in UTC, SUMMARY:Study: Essay, SUMMARY:Due: Essay and END:VCALENDAR. | Returned 200 as text/calendar; charset=utf-8 with 2 events. The file has DTSTART:20261130T180000Z, SUMMARY:Study: Essay, DTSTART:20261203T033700Z, SUMMARY:Due: Essay. | **Pass** |
| TC-08-02 Exports an empty schedule without failing | UC-8 Export Schedule. Add function to download or export schedule as a file | Kevin Tran (KT) | Ahnaf Adib (AA) | New owner with no tasks and no schedule. GET /api/schedule/export.ics with the owner's token. | Export succeeds. The file has BEGIN:VCALENDAR and END:VCALENDAR and no BEGIN:VEVENT. | Returned 200 with a 6 line calendar and 0 events. The owner has 0 study_blocks rows. | **Pass** |
| TC-08-03 Rejects export when logged out | UC-8 Export Schedule. Add function to download or export schedule as a file | Kevin Tran (KT) | Ahnaf Adib (AA) | Owner signs in and logs out (POST /api/auth/logout). Then GET /api/schedule/export.ics with no token, and again with the logged-out token. | The request is refused with 401 Unauthorized and the export is not run. | Logout returned 204. Export with no token returned 401 {"error":"Please sign in again"}, and with the logged-out token 401 {"error":"Please sign in again"}. | **Pass** |
| TC-08-04 Export failure returns a safe error and keeps the schedule | UC-8 Export Schedule. Add function to download or export schedule as a file | Kevin Tran (KT) | Ahnaf Adib (AA) | Owner with study hours Mon 30 Nov 16:00 to 17:00 UTC, task "Essay" due 2026-12-03T03:37:00Z, schedule generated. A second server on port 8113 reaches Supabase through a local relay. The relay is cut, then GET /api/schedule/export.ics goes to port 8113. The schedule is read back on port 8103. | The export returns 500 with no calendar and no internal error details. The saved schedule is unchanged. | Export returned 500 {"error":"Something went wrong on our side. Please try again."}, and the server log has database error line. The main server still shows 1 block, [('Essay', 'd494a5c7-e036-4aba-8017-2e06969afa8c', 'Mon', '16:00', '17:00')]. | **Pass** |
| TC-09-01 Shares a schedule with a registered recipient | UC-9 Share / View Schedule. Add a function to share / view schedules with others | Kevin Tran (KT) | Ahnaf Adib (AA) | Owner with a "Study session" block Mon 30 Nov 15:00 to 16:00 UTC. POST /api/schedule/shares with the recipient's email in capitals (TEMP-KT-B-1796009823@CRAMBERRY.TEST). | The share is created for the recipient, matched without regard to case. Exactly one notification is sent, to the recipient, and it contains the share ID. | Share returned 201 with recipientId equal to the recipient's ID. The recipient has 1 notification, "A study schedule was shared with you. Open /api/schedule/shared-with-me/a155179f-0d83-452a-91cf-2fc3090d8c1e". | **Pass** |
| TC-09-02 Recipient views the shared schedule | UC-9 Share / View Schedule. Add a function to share / view schedules with others | Kevin Tran (KT) | Ahnaf Adib (AA) | Owner with a "Study session" block Mon 30 Nov 15:00 to 16:00 UTC shares with the recipient. Recipient calls GET on the viewEndpoint from the share response, /api/schedule/shared-with-me/{shareId}. | The recipient sees the share with the owner's ID and exactly the owner's study block. | The recipient's view returned 200 {'blocks': [{'assignmentId': 'b873a29f-60d5-43d3-a930-8125daab527a', 'day': 'Mon', 'end': '16:00', 'start': '15:00', 'title': 'Study session'}], 'classes': [], 'createdAt': '2026-11-30T03:38:00Z', 'id': 'bc13b5ad-3e28-4483-b368-41949d5303e8', 'ownerId': '80b00e6a-7e24-4f43-8780-804d6af3ef89', 'ownerName': 'Temp kt', 'viewEndpoint': '/api/schedule/shared-with-me/bc13b5ad-3e28-4483-b368-41949d5303e8'}. The owner's schedule has [('Study session', 'b873a29f-60d5-43d3-a930-8125daab527a', 'Mon', '15:00', '16:00')]. | **Pass** |
| TC-09-03 Shared schedule reflects the owner's edit on refresh | UC-9 Share / View Schedule. Add a function to share / view schedules with others. NFR. When sharing schedules to others it should update in real-time | Kevin Tran (KT) | Ahnaf Adib (AA) | Owner with study hours Mon 30 Nov 15:00 to 16:00 UTC and Tue 01 Dec 16:00 to 17:00 UTC, "Study session" planned on Mon only, shared with the recipient. Recipient views it. Owner moves the block to Tue 01 Dec 16:00 to 17:00 UTC with PATCH /api/schedule/blocks. Recipient views it again. | The first view shows the block at its first time. After the owner moves it, the refreshed view shows one block at the new time. | The first view returned 200 {'blocks': [{'assignmentId': 'e9eae5c8-aa51-4163-9afb-011c15c69151', 'day': 'Mon', 'end': '16:00', 'start': '15:00', 'title': 'Study session'}], 'classes': [], 'createdAt': '2026-11-30T03:38:00Z', 'id': '2a4162b8-02b6-4bd0-ba35-c79e41417296', 'ownerId': '34dab6ff-f748-45db-b735-3ef6a22fff9f', 'ownerName': 'Temp kt', 'viewEndpoint': '/api/schedule/shared-with-me/2a4162b8-02b6-4bd0-ba35-c79e41417296'}. The move returned 200, and the refreshed view returned 200 {'blocks': [{'assignmentId': 'e9eae5c8-aa51-4163-9afb-011c15c69151', 'day': 'Tue', 'end': '17:00', 'start': '16:00', 'title': 'Study session'}], 'classes': [], 'createdAt': '2026-11-30T03:38:00Z', 'id': '2a4162b8-02b6-4bd0-ba35-c79e41417296', 'ownerId': '34dab6ff-f748-45db-b735-3ef6a22fff9f', 'ownerName': 'Temp kt', 'viewEndpoint': '/api/schedule/shared-with-me/2a4162b8-02b6-4bd0-ba35-c79e41417296'}. | **Pass** |
| TC-09-04 Rejects an invalid or unregistered recipient | UC-9 Share / View Schedule. Add a function to share / view schedules with others | Kevin Tran (KT) | Ahnaf Adib (AA) | POST /api/schedule/shares as the owner with "not-an-email", then "missing@utd.edu", then the owner's own email (temp-kt-1796009823@cramberry.test). | An invalid email and the owner's own email are rejected as invalid input. An unregistered email returns not found. No notification is sent. | "not-an-email" returned 400 {'error': 'Enter a valid email address'}, "missing@utd.edu" 404 {'error': 'A registered account with that email was not found'}, and the owner's email 400 {'error': "You can't share a schedule with yourself"}. The owner has 0 share rows. | **Pass** |
| TC-09-05 Denies unauthorized and unauthenticated shared schedule access | UC-9 Share / View Schedule. Add a function to share / view schedules with others | Kevin Tran (KT) | Ahnaf Adib (AA) | Owner shares with the recipient. GET /api/schedule/shared-with-me/{shareId} as the owner, as a third student, and with no token. | The owner and an outsider get not found for the share. A request with no sign-in gets 401 and the view is not run. | The owner got 404 {'error': 'Shared schedule not found'}, the outsider 404 {'error': 'Shared schedule not found'}, and no token 401 {'error': 'Please sign in again'}. The recipient got 200 on the same link. | **Pass** |
| TC-09-06 Deleted event disappears from the shared schedule | UC-9 Share / View Schedule. Add a function to share / view schedules with others. NFR. When sharing schedules to others it should update in real-time | Kevin Tran (KT) | Ahnaf Adib (AA) | Owner with study hours Mon 30 Nov 15:00 to 16:00 UTC and Tue 01 Dec 15:00 to 16:00 UTC. Tasks "Biology Study Session" due 2026-11-30T20:00:00Z and "Physics Study Session" due 2026-12-01T23:59:00Z, schedule generated and shared. Owner deletes the Biology block with DELETE /api/schedule/blocks. Recipient views the share before and after. | The shared view shows 2 blocks. After the owner deletes the Biology block, it shows only the Physics block. | The first view returned 200 {'blocks': [{'assignmentId': '3a9e2bee-c14f-44cf-a88c-af727252639a', 'day': 'Mon', 'end': '16:00', 'start': '15:00', 'title': 'Biology Study Session'}, {'assignmentId': 'd54fa35b-b9de-4dfa-9b70-49d82cf43e3f', 'day': 'Tue', 'end': '16:00', 'start': '15:00', 'title': 'Physics Study Session'}], 'classes': [], 'createdAt': '2026-11-30T03:38:00Z', 'id': '360544de-e169-42f3-850d-9a31f2c38edc', 'ownerId': '7d4d14e1-0ee9-4bcd-99b8-6af3e84dba4a', 'ownerName': 'Temp kt', 'viewEndpoint': '/api/schedule/shared-with-me/360544de-e169-42f3-850d-9a31f2c38edc'}. The delete returned 200, and the refreshed view returned 200 {'blocks': [{'assignmentId': 'd54fa35b-b9de-4dfa-9b70-49d82cf43e3f', 'day': 'Tue', 'end': '16:00', 'start': '15:00', 'title': 'Physics Study Session'}], 'classes': [], 'createdAt': '2026-11-30T03:38:00Z', 'id': '360544de-e169-42f3-850d-9a31f2c38edc', 'ownerId': '7d4d14e1-0ee9-4bcd-99b8-6af3e84dba4a', 'ownerName': 'Temp kt', 'viewEndpoint': '/api/schedule/shared-with-me/360544de-e169-42f3-850d-9a31f2c38edc'}. | **Pass** |

## Checks

**TC-08-01** (Pass)
- ok: owner's schedule has one Essay block on Mon 30 Nov 18:00 to 19:00 UTC
- ok: export returns 200 as a text/calendar attachment
- ok: file has BEGIN:VCALENDAR
- ok: file has DTSTART:20261130T180000Z
- ok: file has SUMMARY:Study: Essay
- ok: file has SUMMARY:Due: Essay
- ok: file has END:VCALENDAR

**TC-08-02** (Pass)
- ok: owner has no study blocks in Supabase
- ok: export returns 200
- ok: file has BEGIN:VCALENDAR
- ok: file has END:VCALENDAR
- ok: file has no BEGIN:VEVENT

**TC-08-03** (Pass)
- ok: logout returns 204
- ok: export with no token returns 401
- ok: export with the logged-out token returns 401
- ok: no calendar is returned

**TC-08-04** (Pass)
- ok: owner's schedule has one Essay block on Mon 30 Nov 16:00 to 17:00 UTC
- ok: second server answered health 200 before the cut
- ok: export returns 500
- ok: response has no calendar
- ok: response is the generic error with no internal details
- ok: schedule from the main server is unchanged
- ok: study_blocks rows in Supabase are unchanged

**TC-09-01** (Pass)
- ok: owner's schedule has one block on Mon 30 Nov 15:00 to 16:00 UTC
- ok: share returns 201
- ok: share's recipientId is the recipient
- ok: schedule_shares row in Supabase links owner and recipient
- ok: recipient has exactly one notification
- ok: owner has no notification
- ok: notification body has the share ID

**TC-09-02** (Pass)
- ok: owner's schedule has one block on Mon 30 Nov 15:00 to 16:00 UTC
- ok: recipient's view returns 200
- ok: view names the owner
- ok: view has exactly the owner's block

**TC-09-03** (Pass)
- ok: owner's schedule has one block on Mon 30 Nov 15:00 to 16:00 UTC
- ok: first view shows one block on Mon 30 Nov 15:00 to 16:00 UTC
- ok: owner's move returns 200
- ok: refreshed view returns 200
- ok: refreshed view shows one block on Tue 01 Dec 16:00 to 17:00 UTC

**TC-09-04** (Pass)
- ok: missing@utd.edu is not a registered account
- ok: "not-an-email" returns 400
- ok: missing@utd.edu returns 404
- ok: owner's own email returns 400
- ok: no schedule_shares row was created
- ok: no notification was sent to the owner

**TC-09-05** (Pass)
- ok: owner opening the share link returns 404
- ok: another student opening it returns 404
- ok: no token returns 401
- ok: no schedule is returned to any of them

**TC-09-06** (Pass)
- ok: owner's schedule has Biology Mon 30 Nov 15:00 to 16:00 UTC and Physics Tue 01 Dec 15:00 to 16:00 UTC
- ok: first view shows 2 blocks
- ok: owner's delete returns 200
- ok: refreshed view returns 200
- ok: refreshed view shows only the Physics block
