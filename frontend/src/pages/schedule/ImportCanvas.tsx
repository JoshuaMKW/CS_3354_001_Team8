import { useEffect, useState, type FormEvent } from 'react';
import { Link } from 'react-router-dom';
import { Layout, PageHead } from '../../components/Layout';
import { useAuth } from '../../auth/AuthContext';
import * as api from '../../api/client';
import type { Course, TaskType } from '../../api/types';
import { browserUtcOffsetMinutes } from '../../lib/time';
import { Check } from './view/controls';
import { courseLabel, errorMessage, fromLocalInputs, toLocalInputs, TYPE_OPTIONS } from './view/shared';
import { guessMinutes } from './create/syllabus';
import { courseCodeFromLabel, matchCourse } from './create/canvas';
import './view/shared.css';
import './UploadSyllabus.css';
import './ImportCanvas.css';

interface Row {
  key: string;
  on: boolean;
  title: string;
  type: TaskType;
  date: string;
  time: string;
  est: string;
  /** A course id, '' for no course, or NEW + the Canvas label to create that course. */
  course: string;
  label: string;
  url: string;
  error?: string;
}

const NEW = 'new:';
const feedKey = (studentId: string) => `cramberry.canvasFeed.${studentId}`;

function savedFeed(studentId: string | undefined): string {
  if (!studentId) return '';
  try {
    return localStorage.getItem(feedKey(studentId)) ?? '';
  } catch {
    return '';
  }
}

function rememberFeed(studentId: string | undefined, url: string | null) {
  if (!studentId) return;
  try {
    if (url) localStorage.setItem(feedKey(studentId), url);
    else localStorage.removeItem(feedKey(studentId));
  } catch {
    /* storage unavailable: nothing is remembered */
  }
}

export default function ImportCanvas() {
  const { student } = useAuth();
  const offset = student?.utcOffsetMinutes ?? browserUtcOffsetMinutes();
  const [courses, setCourses] = useState<Course[]>([]);
  const [feedUrl, setFeedUrl] = useState(() => savedFeed(student?.id));
  const [remember, setRemember] = useState(() => savedFeed(student?.id) !== '');
  const [finding, setFinding] = useState(false);
  const [feedError, setFeedError] = useState<string | null>(null);
  const [rows, setRows] = useState<Row[] | null>(null);
  const [alreadyAdded, setAlreadyAdded] = useState(0);
  const [adding, setAdding] = useState(false);
  const [topError, setTopError] = useState<string | null>(null);
  const [done, setDone] = useState<number | null>(null);

  useEffect(() => {
    api.listCourses().then(setCourses, (e) => setTopError(errorMessage(e)));
  }, []);

  async function findDeadlines(e: FormEvent) {
    e.preventDefault();
    setFinding(true);
    setFeedError(null);
    setTopError(null);
    setDone(null);
    try {
      const preview = await api.previewCanvasImport(feedUrl.trim());
      rememberFeed(student?.id, remember ? feedUrl.trim() : null);
      setAlreadyAdded(preview.alreadyAdded);
      setRows(
        preview.deadlines.map((d) => {
          const local = toLocalInputs(d.dueAt, offset);
          const match = d.courseLabel ? matchCourse(d.courseLabel, courses) : null;
          return {
            key: d.uid || `${d.title}|${d.dueAt}`,
            on: true,
            title: d.title,
            type: d.kind,
            date: local.date,
            time: local.time,
            est: String(guessMinutes(d.title)),
            course: match ? match.id : d.courseLabel ? NEW + d.courseLabel : '',
            label: d.courseLabel,
            url: d.url,
          };
        }),
      );
    } catch (err) {
      setRows(null);
      setFeedError(errorMessage(err));
    } finally {
      setFinding(false);
    }
  }

  const update = (key: string, patch: Partial<Row>) =>
    setRows((rs) => (rs ? rs.map((r) => (r.key === key ? { ...r, ...patch, error: undefined } : r)) : rs));

  const selected = rows?.filter((r) => r.on) ?? [];
  const newLabels = [...new Set((rows ?? []).filter((r) => r.label && !matchCourse(r.label, courses)).map((r) => r.label))];

  async function addDeadlines() {
    if (!rows) return;
    setTopError(null);
    setDone(null);
    let invalid = false;
    const checked = rows.map((r) => {
      if (!r.on) return r;
      let error: string | undefined;
      if (!r.title.trim()) error = 'Needs a title.';
      else if (!fromLocalInputs(r.date, r.time || '23:59', offset)) error = 'Needs a due date.';
      else if (!/^\d+$/.test(r.est.trim()) || Number(r.est) < 1) error = 'Study time must be whole minutes.';
      if (error) invalid = true;
      return { ...r, error };
    });
    setRows(checked);
    if (invalid) {
      setTopError('Fix the highlighted rows, or untick them.');
      return;
    }

    setAdding(true);
    try {
      const created = new Map<string, string>();
      let added = 0;
      const remaining: Row[] = [];
      for (const r of checked) {
        if (!r.on) {
          remaining.push(r);
          continue;
        }
        try {
          let courseId = r.course;
          if (courseId.startsWith(NEW)) {
            const label = courseId.slice(NEW.length);
            if (!created.has(label)) {
              const c = await api.createCourse({ code: courseCodeFromLabel(label), name: '', term: '' });
              setCourses((cs) => [...cs, c]);
              created.set(label, c.id);
            }
            courseId = created.get(label)!;
          }
          await api.createTask({
            title: r.title.trim(),
            dueAt: fromLocalInputs(r.date, r.time || '23:59', offset)!,
            type: r.type,
            courseId: courseId || null,
            estimatedMinutes: Number(r.est),
            notes: r.url ? `Imported from Canvas: ${r.url}` : 'Imported from Canvas',
          });
          added++;
        } catch (e) {
          remaining.push({ ...r, error: errorMessage(e) });
        }
      }
      setRows(remaining.map((r) => (r.course.startsWith(NEW) && created.has(r.label) ? { ...r, course: created.get(r.label)! } : r)));
      setDone(added);
      if (remaining.some((r) => r.error)) setTopError('Some deadlines were not added. Fix them and try again.');
    } catch (e) {
      setTopError(errorMessage(e));
    } finally {
      setAdding(false);
    }
  }

  return (
    <Layout>
      <PageHead
        crumb={['Schedule', 'Create Schedule', 'Import from Canvas']}
        title="Import from Canvas"
        subtitle="Bring your assignment and exam deadlines in from Canvas. Check them, then add the ones you want."
        actions={<Link className="btn vs-a" to="/schedule/create">Back to Create schedule</Link>}
      />
      <main className="us-grid">
        <section className="panel" aria-label="Your Canvas calendar feed">
          <div className="rowhead">
            <h2>Your Canvas feed link</h2>
            <span className="req">step 1</span>
          </div>
          <ol className="ci-steps">
            <li>In Canvas, open <b>Calendar</b>.</li>
            <li>At the bottom of the right side, choose <b>Calendar Feed</b>.</li>
            <li>Copy the link it shows and paste it here.</li>
          </ol>
          <div className="why us-note">
            The link is private, like a password for your Canvas calendar. Cramberry uses it to read your deadlines
            and doesn't keep it.
          </div>
          <form onSubmit={(e) => void findDeadlines(e)}>
            <div className="field">
              <label htmlFor="ci-url">Calendar feed link</label>
              <input
                id="ci-url"
                className={`input${feedError ? ' bad' : ''}`}
                type="url"
                inputMode="url"
                autoComplete="off"
                spellCheck={false}
                placeholder="https://school.instructure.com/feeds/calendars/user_….ics"
                value={feedUrl}
                onChange={(e) => {
                  setFeedUrl(e.target.value);
                  setFeedError(null);
                }}
              />
              {feedError && <p className="errtext" role="alert">{feedError}</p>}
            </div>
            <div className="ci-remember">
              <Check
                checked={remember}
                onChange={(on) => {
                  setRemember(on);
                  if (!on) rememberFeed(student?.id, null);
                }}
              >
                Remember this link on this device
              </Check>
            </div>
            <div className="footbuttons">
              <span className="hint">Only assignments, quizzes and exams that are still ahead.</span>
              <button type="submit" className="btn primary" disabled={!feedUrl.trim() || finding}>
                {finding ? 'Finding…' : 'Find deadlines'}
              </button>
            </div>
          </form>
        </section>

        <section className="panel" aria-label="Deadlines found">
          <div className="rowhead">
            <h2>Deadlines found</h2>
            <span className="req">step 2: check and pick</span>
          </div>
          {done != null && done > 0 && (
            <div className="alert us-done" role="status">
              Added {done} {done === 1 ? 'deadline' : 'deadlines'}. Cramberry will re-plan your week.
              <div className="actions">
                <Link className="btn small primary vs-a" to="/schedule/create">Generate my schedule</Link>
                <Link className="btn small vs-a" to="/schedule">View schedule</Link>
              </div>
            </div>
          )}
          {alreadyAdded > 0 && rows != null && (
            <p className="hint ci-already">
              {alreadyAdded} {alreadyAdded === 1 ? 'deadline is' : 'deadlines are'} already in Cramberry, so{' '}
              {alreadyAdded === 1 ? "it isn't" : "they aren't"} listed again.
            </p>
          )}
          {rows == null ? (
            <p className="hint">Paste your feed link, then press Find deadlines.</p>
          ) : rows.length === 0 && done == null ? (
            <p className="hint">No new upcoming deadlines in this feed.</p>
          ) : (
            rows.length > 0 && (
              <>
                <ul className="us-rows">
                  {rows.map((r) => (
                    <li key={r.key} className={`us-item${r.on ? '' : ' us-off'}`}>
                      <div className="ci-row">
                        <Check checked={r.on} onChange={(on) => update(r.key, { on })} label={`Add ${r.title || 'this deadline'}`} />
                        <input className={`input${r.error && /title/i.test(r.error) ? ' bad' : ''}`} aria-label="Title" value={r.title} onChange={(e) => update(r.key, { title: e.target.value })} />
                        <select className="input" aria-label="Course" value={r.course} onChange={(e) => update(r.key, { course: e.target.value })}>
                          <option value="">No course</option>
                          {courses.map((c) => <option key={c.id} value={c.id}>{courseLabel(c)}</option>)}
                          {newLabels.map((l) => <option key={l} value={NEW + l}>New: {courseCodeFromLabel(l)}</option>)}
                        </select>
                      </div>
                      <div className="ci-details">
                        <select className="input" aria-label="Type" value={r.type} onChange={(e) => update(r.key, { type: e.target.value as TaskType })}>
                          {TYPE_OPTIONS.map((o) => <option key={o.value} value={o.value}>{o.label}</option>)}
                        </select>
                        <input type="date" className={`input${r.error && /date|due/i.test(r.error) ? ' bad' : ''}`} aria-label="Due date" value={r.date} onChange={(e) => update(r.key, { date: e.target.value })} />
                        <input type="time" className="input" aria-label="Due time" value={r.time} onChange={(e) => update(r.key, { time: e.target.value })} />
                        <label className="ci-minutes">
                          <input className={`input${r.error && /minutes/i.test(r.error) ? ' bad' : ''}`} inputMode="numeric" aria-label="Study time needed, in minutes" value={r.est} onChange={(e) => update(r.key, { est: e.target.value })} />
                          <span aria-hidden="true">min of study</span>
                        </label>
                      </div>
                      {r.label && (
                        <p className="us-source">
                          Canvas: {r.label}
                          {r.url && <> · <a href={r.url} target="_blank" rel="noreferrer noopener">open in Canvas</a></>}
                        </p>
                      )}
                      {r.error && <p className="errtext">{r.error}</p>}
                    </li>
                  ))}
                </ul>
              </>
            )
          )}
          {rows != null && rows.length > 0 && (
            <div className="summary">
              {topError ? <p className="errtext" role="alert">{topError}</p> : <span className="hint us-count">{selected.length} of {rows.length} selected</span>}
              <button type="button" className="btn primary" disabled={!selected.length || adding} onClick={() => void addDeadlines()}>
                {adding ? 'Adding…' : `Add ${selected.length} ${selected.length === 1 ? 'deadline' : 'deadlines'}`}
              </button>
            </div>
          )}
          {rows != null && rows.length === 0 && topError && <p className="errtext" role="alert">{topError}</p>}
        </section>
      </main>
    </Layout>
  );
}
