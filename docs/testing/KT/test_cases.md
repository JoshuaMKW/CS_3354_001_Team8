# Software Testing — Functional Test Cases (KT)

**Project:** Cramberry (Group 8)

**Test author:** Kevin Tran (KT)
**Use cases covered:** UC-8 Export Schedule, UC-9 Share / View Schedule

IDs follow the team's `TC-<use case>-<n>` scheme. The test cases are grouped by use case and cover successful flows, alternative flows, invalid input, authorization, integration, and nonfunctional behavior. They are black-box tests: expected behavior comes from the requirements and use-case definitions rather than implementation details.

Actual results and pass/fail values are recorded in [results.md](results.md).

---

## UC-8 — Export Schedule

> **Purpose:** Let a student download or export their schedule as a file.

### TC-08-01 — Exports a Populated Schedule

| Field | Value |
| :--- | :--- |
| **Test case ID** | TC-08-01 |
| **Test author** | Kevin Tran (KT) |
| **Use case** | UC-8 Export Schedule |
| **Test level** | System (end to end) |
| **Requirement** | UC-8: Add a function to download or export a schedule as a file. |
| **Preconditions** | The test student is signed in. The student has at least one study block and one upcoming task. |
| **Test steps** | 1. Generate or add a study block for the test student. <br>2. From the Schedule page, click **Export**. <br>3. Open the downloaded file and inspect its calendar contents. |
| **Expected result** | The export succeeds and downloads as an iCalendar file. The file contains `BEGIN:VCALENDAR`, a `DTSTART` for the study block, `SUMMARY:Study: <task name>`, a due-event `DTSTART` and `SUMMARY:Due: <task name>`, and `END:VCALENDAR`. |
| **Actual result** | *Leave blank until the test is run.* |
| **Pass/Fail** | *Leave blank until the actual result is compared with the expected result.* |

### TC-08-02 — Exports an Empty Schedule

| Field | Value |
| :--- | :--- |
| **Test case ID** | TC-08-02 |
| **Test author** | Kevin Tran (KT) |
| **Use case** | UC-8 Export Schedule |
| **Test level** | System |
| **Requirement** | UC-8: The export function shall remain usable when a schedule contains no study blocks. |
| **Preconditions** | The test student is signed in and has no tasks and no study blocks. |
| **Test steps** | 1. Open the Schedule page. <br>2. Click **Export**. <br>3. Open or inspect the downloaded file. |
| **Expected result** | Export succeeds with an empty, valid iCalendar document. The file contains `BEGIN:VCALENDAR` and `END:VCALENDAR`, with no `BEGIN:VEVENT` entries. |
| **Actual result** | *Leave blank until the test is run.* |
| **Pass/Fail** | *Leave blank until the actual result is compared with the expected result.* |

### TC-08-03 — Rejects Export When Logged Out

| Field | Value |
| :--- | :--- |
| **Test case ID** | TC-08-03 |
| **Test author** | Kevin Tran (KT) |
| **Use case** | UC-8 Export Schedule |
| **Test level** | System / Authorization |
| **Requirement** | UC-8: Schedule export shall require authentication and shall not expose a student's schedule to an unauthenticated or logged-out session. |
| **Preconditions** | The test student has signed in and has at least one study block. The student then signs out. |
| **Test steps** | 1. Sign out. <br>2. Request `/api/schedule/export.ics` without an authentication token. <br>3. Repeat the request with the token that was invalidated by logout. |
| **Expected result** | Both requests are refused with `401 Unauthorized`. The response does not contain a calendar or schedule data. |
| **Actual result** | *Leave blank until the test is run.* |
| **Pass/Fail** | *Leave blank until the actual result is compared with the expected result.* |

### TC-08-04 — Export Failure Is Safe and Preserves the Schedule

| Field | Value |
| :--- | :--- |
| **Test case ID** | TC-08-04 |
| **Test author** | Kevin Tran (KT) |
| **Use case** | UC-8 Export Schedule |
| **Test level** | Integration / Failure handling |
| **Requirement** | UC-8: The system shall handle export failures safely without changing or exposing the student's schedule. |
| **Preconditions** | The test student is signed in and has a saved schedule. The database connection used by the export server is unavailable. |
| **Test steps** | 1. Confirm that the schedule is saved. <br>2. Disconnect the export server from the database. <br>3. Request `/api/schedule/export.ics`. <br>4. Restore database access and read the schedule again. |
| **Expected result** | Export returns `500` with a generic error such as "Something went wrong on our side. Please try again." The response contains no calendar and no internal error details. The saved schedule is unchanged. |
| **Actual result** | *Leave blank until the test is run.* |
| **Pass/Fail** | *Leave blank until the actual result is compared with the expected result.* |

---

## UC-9 — Share / View Schedule

> **Purpose:** Let a student share their schedule with a registered recipient and let the recipient view the shared schedule.

### TC-09-01 — Shares a Schedule with a Registered Recipient

| Field | Value |
| :--- | :--- |
| **Test case ID** | TC-09-01 |
| **Test author** | Kevin Tran (KT) |
| **Use case** | UC-9 Share / View Schedule |
| **Test level** | Integration (Schedule Sharing + Database + Notifications) |
| **Requirement** | UC-9: Add a function to share a schedule with another registered student. |
| **Preconditions** | Owner and recipient accounts exist and are distinct. The owner has at least one saved study block. |
| **Test steps** | 1. Sign in as the owner. <br>2. Create a share for the recipient using the recipient's email in a different case than the account record. <br>3. Inspect the share response and recipient notifications. |
| **Expected result** | The share is created for the recipient despite the email capitalization. Exactly one recipient notification is created and contains the share ID. The owner receives no notification. |
| **Actual result** | *Leave blank until the test is run.* |
| **Pass/Fail** | *Leave blank until the actual result is compared with the expected result.* |

### TC-09-02 — Recipient Views the Shared Schedule

| Field | Value |
| :--- | :--- |
| **Test case ID** | TC-09-02 |
| **Test author** | Kevin Tran (KT) |
| **Use case** | UC-9 Share / View Schedule |
| **Test level** | Integration / Authorization |
| **Requirement** | UC-9: A recipient shall be able to view the owner's shared schedule. |
| **Preconditions** | The owner has a saved study block and has created a share for the recipient. The recipient is signed in. |
| **Test steps** | 1. From the share response, get the recipient view endpoint. <br>2. Sign in as the recipient. <br>3. Request the shared schedule view endpoint. <br>4. Compare the response with the owner's schedule. |
| **Expected result** | The recipient receives `200` and sees the owner's ID and exactly the owner's study blocks. |
| **Actual result** | *Leave blank until the test is run.* |
| **Pass/Fail** | *Leave blank until the actual result is compared with the expected result.* |

### TC-09-03 — Shared Schedule Reflects an Owner Edit on Refresh

| Field | Value |
| :--- | :--- |
| **Test case ID** | TC-09-03 |
| **Test author** | Kevin Tran (KT) |
| **Use case** | UC-9 Share / View Schedule |
| **Test level** | Integration |
| **Requirement** | UC-9 / NFR: Sharing a schedule shall update when the owner changes the schedule. |
| **Preconditions** | The owner has one saved study block and an available time on another day. The owner has shared the schedule with the recipient. |
| **Test steps** | 1. Recipient views the shared schedule. <br>2. Owner moves the study block to a different available time. <br>3. Recipient refreshes the shared schedule view. |
| **Expected result** | The first view shows the block at the original time. After the owner moves it, the refreshed view shows exactly one block at the new time. |
| **Actual result** | *Leave blank until the test is run.* |
| **Pass/Fail** | *Leave blank until the actual result is compared with the expected result.* |

### TC-09-04 — Rejects an Invalid or Unregistered Recipient

| Field | Value |
| :--- | :--- |
| **Test case ID** | TC-09-04 |
| **Test author** | Kevin Tran (KT) |
| **Use case** | UC-9 Share / View Schedule |
| **Test level** | System / Invalid input |
| **Requirement** | UC-9: The system shall validate recipient input and shall not share a schedule with invalid or nonexistent accounts or the owner. |
| **Preconditions** | The test student is signed in as the owner and has no existing shares for the test recipients. |
| **Test steps** | 1. Attempt to share with `not-an-email`. <br>2. Attempt to share with a valid-looking email that is not registered. <br>3. Attempt to share with the owner's own email. <br>4. Inspect share and notification records. |
| **Expected result** | An invalid email and the owner's own email return `400`. An unregistered email returns `404`. No share is created and no notification is sent. |
| **Actual result** | *Leave blank until the test is run.* |
| **Pass/Fail** | *Leave blank until the actual result is compared with the expected result.* |

### TC-09-05 — Denies Unauthorized and Unauthenticated Shared Schedule Access

| Field | Value |
| :--- | :--- |
| **Test case ID** | TC-09-05 |
| **Test author** | Kevin Tran (KT) |
| **Use case** | UC-9 Share / View Schedule |
| **Test level** | System / Authorization |
| **Requirement** | UC-9: Only the designated recipient shall view a shared schedule. |
| **Preconditions** | Owner has created a share for the recipient. |
| **Test steps** | 1. Request the shared-schedule endpoint as the owner. <br>2. Request it as an unrelated student. <br>3. Request it with no authentication token. |
| **Expected result** | The owner and unrelated student receive `404` and no schedule data. The unauthenticated request receives `401`. |
| **Actual result** | *Leave blank until the test is run.* |
| **Pass/Fail** | *Leave blank until the actual result is compared with the expected result.* |

### TC-09-06 — Deleted Event Disappears from the Shared Schedule

| Field | Value |
| :--- | :--- |
| **Test case ID** | TC-09-06 |
| **Test author** | Kevin Tran (KT) |
| **Use case** | UC-9 Share / View Schedule |
| **Test level** | Integration |
| **Requirement** | UC-9 / NFR: A shared schedule shall reflect deletions made by the owner in real time. |
| **Preconditions** | The owner has at least two study blocks and has shared the schedule with the recipient. The recipient can open the shared view. |
| **Test steps** | 1. Recipient views the shared schedule and records the blocks. <br>2. Owner deletes one study block. <br>3. Recipient refreshes the shared schedule view. |
| **Expected result** | The first view shows both blocks. The refreshed view shows the remaining blocks only, with the deleted block absent. |
| **Actual result** | *Leave blank until the test is run.* |
| **Pass/Fail** | *Leave blank until the actual result is compared with the expected result.* |

---

## Traceability Summary

| Test case | Use case | Requirement | Category |
| :--- | :--- | :--- | :--- |
| TC-08-01 | UC-8 | Export schedule as iCalendar | Successful flow |
| TC-08-02 | UC-8 | Export an empty schedule | Alternative flow |
| TC-08-03 | UC-8 | Authentication required for export | Authorization |
| TC-08-04 | UC-8 | Safe failure and schedule preservation | Integration / Failure handling |
| TC-09-01 | UC-9 | Share with registered recipient | Successful flow |
| TC-09-02 | UC-9 | Recipient can view shared schedule | Integration / Authorization |
| TC-09-03 | UC-9 | Shared schedule updates after owner edit | Integration / Real-time update |
| TC-09-04 | UC-9 | Recipient validation | Invalid input |
| TC-09-05 | UC-9 | Unauthorized access denied | Authorization |
| TC-09-06 | UC-9 | Shared schedule updates after owner deletion | Integration / Real-time update |
