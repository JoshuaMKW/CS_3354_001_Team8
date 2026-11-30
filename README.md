# CS_3354_001_Team8

GitHub repository for Software Engineering, Fall 2026, Team 8.

## People

- [Joshua Alston](https://github.com/JoshuaMKW)
- [James Reid Thompson](https://github.com/gamedifficulity)
- [Jonathan Lee](https://github.com/Fallen-Azurel)
- [Risha Mothukuru](https://github.com/rishamothukuru)
- [Ahnaf Adib](https://github.com/KoldAd1b)
- [Nishanth Kandula](https://github.com/coder6448)
- [Kevin Tran](https://github.com/KyberKitsu)

## About Cramberry

Cramberry, our AI Student Planner, is a web app that plans a student's study time. Students enter their courses, assignments, exams and deadlines, or paste in a syllabus, and mark the hours they are free to study. Cramberry asks Claude Haiku 5.5 for a weekly study schedule, checks it against the deadlines and free hours, and plans again when a task or deadline changes. Students can also ask a chatbot about their tasks and schedule.

The [Statement of Work](SOW.md) and [Ways of Work](WOW.md) describe how the team works and what each member contributes.

## Running Cramberry

Cramberry has a C++ backend in [`backend/`](backend/README.md) and a React frontend in [`frontend/`](frontend/README.md). It stores its data in Supabase and uses Claude Haiku 5.5 through OpenRouter to build schedules and answer chatbot questions.

### What you need

- Git, CMake 3.20 or newer, a C++20 compiler and [vcpkg](https://github.com/microsoft/vcpkg)
- Node.js 20 or newer
- Python 3, only for the live tests

### 1. Add the keys

The Supabase connection strings and the OpenRouter API key are not in this repository. We sent them in our eLearning submission comment.

```bash
git clone https://github.com/JoshuaMKW/CS_3354_001_Team8.git
cd CS_3354_001_Team8
cp backend/.env.example backend/.env
```

Open `backend/.env`. Paste the API key into `OPENROUTER_API_KEY`, and paste one of the two database URLs into `CRAMBERRY_DATABASE_URL`. Both URLs reach the same database. Use the one your network supports:

| Connection | Needs | URL (the password is in the submission comment) |
| :--- | :--- | :--- |
| Direct connection | IPv6 | `postgresql://postgres:<password>@db.iklxxubjyysgrzeerpsd.supabase.co:5432/postgres` |
| Session pooler | IPv4 | `postgresql://postgres.iklxxubjyysgrzeerpsd:<password>@aws-1-us-west-2.pooler.supabase.com:5432/postgres` |

The direct host has only an IPv6 address. On a network without IPv6, the direct URL fails with an error such as `could not translate host name` or `Network is unreachable`. The pooler host has IPv4 addresses and forwards the connection to the database. Its user name includes the project ref, `postgres.iklxxubjyysgrzeerpsd`, so the pooler knows which database to use.

To check whether your network has IPv6, run:

```bash
curl -6 https://ifconfig.co
```

If it prints an address, you can use the direct connection. If it fails, use the session pooler. If you aren't sure, use the session pooler, because almost every network has IPv4.

### 2. Build and start the backend

```bash
cmake -S backend -B backend/out/build -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake -DVCPKG_MANIFEST_FEATURES=supabase
cmake --build backend/out/build --config Debug
set -a; . backend/.env; set +a
backend/out/build/cramberry_server
```

The first configure installs the C++ libraries and takes about 5 minutes. When the server is up, <http://127.0.0.1:8080/api/health> should report `"database": true` and `"ai": true`. The PowerShell commands for Windows are in [`backend/README.md`](backend/README.md).

### 3. Start the frontend

In a second terminal:

```bash
cd frontend
npm install
npm run dev
```

Open <http://localhost:3000>. Sign in with `student@cramberry.test` and password `Cramberry123`, or create your own account.

### 4. Run the tests

The unit tests need no keys:

```bash
ctest --test-dir backend/out/build -C Debug --output-on-failure
```

The live tests run against Supabase and OpenRouter and read the same `backend/.env`. The commands are in [How to run](docs/testing/Assignment5_Functional_Test_Results.md#how-to-run). That page also links every member's test cases, each with its inputs, expected result, actual result and Pass/Fail status.

## License

Cramberry is licensed under the GNU General Public License, version 3. See [LICENSE](LICENSE).
