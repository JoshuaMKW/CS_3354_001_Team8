// UC-9 Share / View Schedule: share with a classmate, revoke, and open schedules shared with you.
import { useCallback, useEffect, useState, type FormEvent } from 'react';
import * as api from '../../../api/client';
import type { OwnedShare, ReceivedShare, SharedSchedule } from '../../../api/types';
import { CalendarLegend } from '../../../components/CalendarLegend';
import { formatDuration, toMinutes } from '../../../lib/time';
import { WeekCalendar } from './WeekCalendar';
import { errorMessage } from './shared';

export function SharePanel() {
  const [owned, setOwned] = useState<OwnedShare[] | null>(null);
  const [received, setReceived] = useState<ReceivedShare[] | null>(null);
  const [loadError, setLoadError] = useState<string | null>(null);
  const [email, setEmail] = useState('');
  const [sharing, setSharing] = useState(false);
  const [shareError, setShareError] = useState<string | null>(null);
  const [shareNote, setShareNote] = useState<string | null>(null);
  const [revoking, setRevoking] = useState<string | null>(null);
  const [opened, setOpened] = useState<SharedSchedule | null>(null);
  const [openError, setOpenError] = useState<string | null>(null);

  const load = useCallback(async () => {
    setLoadError(null);
    try {
      const [mine, theirs] = await Promise.all([api.listMyShares(), api.listSharedWithMe()]);
      setOwned(mine);
      setReceived(theirs);
    } catch (e) {
      setLoadError(errorMessage(e));
    }
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  async function share(e: FormEvent) {
    e.preventDefault();
    setSharing(true);
    setShareError(null);
    setShareNote(null);
    try {
      const created = await api.shareSchedule(email.trim());
      setOwned(await api.listMyShares());
      setEmail('');
      setShareNote(`Shared with ${created.recipientEmail}.`);
    } catch (err) {
      setShareError(errorMessage(err));
    } finally {
      setSharing(false);
    }
  }

  async function revoke(s: OwnedShare) {
    setRevoking(s.id);
    setShareError(null);
    setShareNote(null);
    try {
      await api.revokeShare(s.id);
      setOwned(await api.listMyShares());
      setShareNote(`${s.recipientEmail} can no longer see your schedule.`);
    } catch (err) {
      setShareError(errorMessage(err));
    } finally {
      setRevoking(null);
    }
  }

  async function open(s: ReceivedShare) {
    setOpenError(null);
    try {
      setOpened(await api.getSharedSchedule(s.id));
    } catch (err) {
      setOpened(null);
      if (err instanceof api.ApiError && err.status === 404) {
        setOpenError(`${s.ownerName} no longer shares this schedule with you.`);
        setReceived((list) => list && list.filter((r) => r.id !== s.id));
      } else {
        setOpenError(errorMessage(err));
      }
    }
  }

  const openedMinutes = opened?.blocks.reduce((sum, b) => sum + toMinutes(b.end) - toMinutes(b.start), 0) ?? 0;

  return (
    <>
      {loadError && (
        <div className="alert" role="alert">
          Couldn't load sharing: {loadError}
          <div className="actions">
            <button type="button" className="btn small" onClick={() => void load()}>Try again</button>
          </div>
        </div>
      )}
      <div className="vs-share" id="share">
        <section className="panel" aria-label="Share your schedule">
          <div className="rowhead">
            <h2>Share your schedule</h2>
          </div>
          <p className="hint">Classmates you share with see this week's study tasks and class times, read-only.</p>
          <form className="vs-share-form" onSubmit={(e) => void share(e)}>
            <div className="field">
              <label htmlFor="vs-share-email">Classmate's email</label>
              <input
                id="vs-share-email"
                className="input"
                type="email"
                required
                placeholder="classmate@utdallas.edu"
                value={email}
                onChange={(e) => setEmail(e.target.value)}
              />
            </div>
            <button type="submit" className="btn primary" disabled={sharing || !email.trim()}>
              {sharing ? 'Sharing…' : 'Share'}
            </button>
          </form>
          {shareError && <p className="errtext" role="alert">{shareError}</p>}
          {shareNote && <p className="hint" role="status">{shareNote}</p>}
          <h3 className="vs-share-sub">Shared with</h3>
          {owned === null ? (
            !loadError && <p className="muted">Loading…</p>
          ) : owned.length === 0 ? (
            <p className="muted">You haven't shared your schedule with anyone.</p>
          ) : (
            <ul className="list" aria-label="People who can see your schedule">
              {owned.map((s) => (
                <li key={s.id}>
                  <span>{s.recipientEmail}</span>
                  <button
                    type="button"
                    className="btn small"
                    disabled={revoking === s.id}
                    onClick={() => void revoke(s)}
                  >
                    {revoking === s.id ? 'Revoking…' : 'Revoke'}
                  </button>
                </li>
              ))}
            </ul>
          )}
        </section>

        <section className="panel" aria-label="Shared with me">
          <div className="rowhead">
            <h2>Shared with me</h2>
            <button type="button" className="btn small" onClick={() => void load()}>Refresh</button>
          </div>
          {openError && <p className="errtext" role="alert">{openError}</p>}
          {received === null ? (
            !loadError && <p className="muted">Loading…</p>
          ) : received.length === 0 ? (
            <p className="muted">No one has shared a schedule with you yet.</p>
          ) : (
            <ul className="list" aria-label="Schedules shared with you">
              {received.map((s) => (
                <li key={s.id}>
                  <span>{s.ownerName}</span>
                  <button type="button" className="btn small" onClick={() => void open(s)}>
                    Open
                  </button>
                </li>
              ))}
            </ul>
          )}
        </section>
      </div>

      {opened && (
        <section className="panel" aria-label={`${opened.ownerName}'s schedule`}>
          <div className="weekbar">
            <strong>{opened.ownerName}'s schedule</strong>
            <span className="vs-total">
              Read-only. {opened.blocks.length} study {opened.blocks.length === 1 ? 'task' : 'tasks'},{' '}
              {formatDuration(openedMinutes)} of study
            </span>
            <CalendarLegend personal={false} />
            <button type="button" className="btn small vs-share-close" onClick={() => setOpened(null)}>
              Close
            </button>
          </div>
          <WeekCalendar
            blocks={opened.blocks}
            classes={opened.classes}
            personal={[]}
            labels={{}}
            utcOffsetMinutes={0}
          />
          {opened.blocks.length === 0 && <p className="vs-empty-note">No study tasks on this schedule yet.</p>}
        </section>
      )}
    </>
  );
}
