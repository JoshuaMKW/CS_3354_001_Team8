import { useState } from 'react';
import * as api from '../../../api/client';
import type { Course, CourseMeeting, MeetingKind } from '../../../api/types';
import { KIND_OPTIONS, meetingProblem, nextMeeting } from '../../../lib/classTimes';
import { DAYS } from '../../../lib/time';
import { courseLabel, errorMessage } from '../view/shared';

interface Props {
  course: Course;
  onSaved(): Promise<void> | void;
  onCancel(): void;
}

/** Rows of day, start, end and Lecture/Study for one course, saved together. */
export function ClassTimesEditor({ course, onSaved, onCancel }: Props) {
  const [rows, setRows] = useState<CourseMeeting[]>(course.meetings);
  const [error, setError] = useState<string | null>(null);
  const [saving, setSaving] = useState(false);
  const name = courseLabel(course);

  const set = (i: number, patch: Partial<CourseMeeting>) => {
    setRows(rows.map((r, j) => (j === i ? { ...r, ...patch } : r)));
    setError(null);
  };

  async function save() {
    const problem = rows.map(meetingProblem).find((p) => p !== null);
    if (problem) {
      setError(problem);
      return;
    }
    setSaving(true);
    setError(null);
    try {
      await api.updateCourse(course.id, { meetings: rows });
      await onSaved();
    } catch (e) {
      setError(errorMessage(e));
    } finally {
      setSaving(false);
    }
  }

  return (
    <div className="cs-meetings cs-full" role="group" aria-label={`Class times for ${name}`}>
      {rows.length === 0 && (
        <p className="hint">No class times yet. Add when {name} meets, or study time you want to keep for it every week.</p>
      )}
      {rows.map((m, i) => {
        const bad = error !== null && meetingProblem(m) !== null;
        return (
          <div className="cs-meeting" key={i}>
            <select className="input" aria-label="Day" value={m.day} onChange={(e) => set(i, { day: e.target.value as CourseMeeting['day'] })}>
              {DAYS.map((d) => <option key={d} value={d}>{d}</option>)}
            </select>
            <input className={`input${bad ? ' bad' : ''}`} type="time" step={300} aria-label="Starts" value={m.start}
              onChange={(e) => set(i, { start: e.target.value })} />
            <input className={`input${bad ? ' bad' : ''}`} type="time" step={300} aria-label="Ends" value={m.end}
              onChange={(e) => set(i, { end: e.target.value })} />
            <select className="input" aria-label="Kind" value={m.kind} onChange={(e) => set(i, { kind: e.target.value as MeetingKind })}>
              {KIND_OPTIONS.map((o) => <option key={o.value} value={o.value}>{o.label}</option>)}
            </select>
            <button type="button" className="linkish" onClick={() => setRows(rows.filter((_, j) => j !== i))}>Remove</button>
          </div>
        );
      })}
      <div className="cs-meeting-actions">
        <button type="button" className="btn small" onClick={() => setRows([...rows, nextMeeting(rows)])}>Add a time</button>
        <span className="cs-row-actions">
          <button type="button" className="btn small" onClick={onCancel}>Cancel</button>
          <button type="button" className="btn small primary" disabled={saving} onClick={() => void save()}>
            {saving ? 'Saving…' : 'Save class times'}
          </button>
        </span>
      </div>
      {error && <p className="errtext" role="alert">{error}</p>}
    </div>
  );
}
