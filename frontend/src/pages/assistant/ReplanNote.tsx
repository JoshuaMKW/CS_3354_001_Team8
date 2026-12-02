import { useEffect, useState } from 'react';
import { getReplan } from '../../api/client';
import { POLL_MS } from '../../lib/chatRun';

const WAIT_MS = 20_000;
/** Older messages don't poll: the server forgets tickets on restart and the outcome is long settled. */
const FRESH_MS = 2 * 60_000;

type Outcome = { kind: 'pending' } | { kind: 'done' } | { kind: 'failed'; text: string } | { kind: 'none' };

/** Follows the background re-plan a run queued, like the task pages do, and says how it went. */
export function ReplanNote({ ticket, at }: { ticket: number; at: number }) {
  const fresh = Date.now() - at < FRESH_MS;
  const [outcome, setOutcome] = useState<Outcome>(fresh ? { kind: 'pending' } : { kind: 'none' });

  useEffect(() => {
    if (!fresh) return;
    let cancelled = false;
    (async () => {
      const t0 = Date.now();
      while (!cancelled && Date.now() - t0 < WAIT_MS) {
        const status = await getReplan(ticket).catch(() => null);
        if (cancelled) return;
        if (status?.state === 'done') return setOutcome({ kind: 'done' });
        if (status?.state === 'failed') {
          const text = [status.message, ...status.details].filter(Boolean).join(' ');
          return setOutcome({ kind: 'failed', text: text || "The planner couldn't re-plan your week." });
        }
        if (status?.state === 'skipped' || status?.state === 'unknown') return setOutcome({ kind: 'none' });
        await new Promise((r) => setTimeout(r, POLL_MS));
      }
      if (!cancelled) setOutcome({ kind: 'none' });
    })();
    return () => {
      cancelled = true;
    };
  }, [ticket, fresh]);

  if (outcome.kind === 'none') return null;
  return (
    <p className={`ai-replan is-${outcome.kind}`} role="status">
      {outcome.kind === 'pending' && 'Updating your schedule in the background…'}
      {outcome.kind === 'done' && 'Your schedule is updated.'}
      {outcome.kind === 'failed' && `Your schedule wasn't updated. ${outcome.text}`}
    </p>
  );
}
