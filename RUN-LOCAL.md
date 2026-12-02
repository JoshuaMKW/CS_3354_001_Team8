# Run Cramberry locally

This project extends JoshuaMKW/CS_3354_001_Team8 at commit `149f8bb`, retaining its React frontend, Drogon C++ backend, controllers, repositories, and tests. Work is on the local `completed-project` branch. Nothing has been published.

## Start on this computer

Double-click **Start Cramberry.cmd** in this folder, then open **http://127.0.0.1:3000** in Google Chrome. Keep the terminal open; Ctrl+C stops the application. Node.js must be installed. The launcher uses the compiled backend and frontend build.

Create an account on the sign-up page. The current private configuration persists accounts, courses, tasks, preferences, schedules, and notifications in Supabase PostgreSQL. Browser storage holds the login session and timer state. Existing SQLite data has not been migrated.

The launcher reads `backend/.env` automatically. The private `CRAMBERRY_DATABASE_URL` now uses the verified Supabase session pooler with SSL required. Connection authentication, a temporary write/read with rollback, and the actual backend health check passed. If you leave this variable empty, the app uses `backend/cramberry.db` instead. Changing the connection does not copy existing SQLite data. The ZIP excludes `.env`; configure your own private file when extracting it elsewhere.

OpenRouter uses the private key in `backend/.env`. No key is embedded in the frontend. Without a working AI service, schedule generation uses the existing local planner and AI chat/estimates report an unavailable-service error.

## Build from source

Install Node.js 22.12+ (or a newer supported version), CMake, Visual Studio C++ Build Tools, and vcpkg. Follow `backend/README.md` to configure the C++ dependencies. This computer uses the adjacent `../tools/vcpkg` checkout and Visual Studio 2019.

```powershell
npm ci --prefix frontend
npm run build --prefix frontend
cmake --build backend/out/build --config Release --parallel 4
node scripts/start.mjs
```

## Verification

```powershell
npm test --prefix frontend
ctest --test-dir backend/out/build -C Release --output-on-failure
node scripts/start.mjs --test
# In another terminal, while the isolated test server is running:
npm run smoke --prefix frontend
npm run responsive --prefix frontend
```

`--test` uses `test-results/e2e.db` and disables paid AI calls. Never run the existing destructive smoke tests against a database containing your real coursework.

## Added functionality

- Authenticator-based MFA in Account → Profile; enabling/disabling it signs out existing sessions. Keep access to your authenticator: account recovery is not implemented.
- Text-based PDF syllabus extraction in the existing upload/preview workflow. Image-only scans need OCR before import.
- Subtasks attached to an existing task, plus optional AI effort estimates. Parent and child effort are independent; avoid entering the same work twice.
- Share/revoke schedules with another registered student; received views are read-only and refresh every five seconds.
- Study timer state survives navigation and reloads on the same device.
- Windows compatibility fixes and patched frontend dependencies.

## Configuration limits

Reminders stay in the in-app inbox. To deliver them externally, set BREVO_API_KEY, EMAIL_FROM (a verified Brevo sender), and BREVO_SMS_SENDER (an approved sender for the destination country) in backend/.env. The Brevo key needs permissions for each enabled channel, and SMS requires account credits. Users can opt in under Account > Notifications and should enter an international phone number starting with + for SMS. Study times use the account's UTC offset, so update it after a daylight-saving change. Google Calendar synchronization is not implemented; inactive planning controls have been removed.

Keep `.env`, SQLite files, build caches, and dependency folders out of Git. Do not publish credentials. This local launcher binds to loopback only; internet hosting needs HTTPS and deployment configuration.

## Verified on this computer

108 C++ tests, 23 frontend unit/parser checks, 10 browser smoke checks, 64 responsive/touch checks, added-feature API checks, and PDF/timer browser checks passed. Live OpenRouter chat, effort estimates, and schedule generation passed using the key loaded from `.env`. The final frontend dependency audit reported zero vulnerabilities.
