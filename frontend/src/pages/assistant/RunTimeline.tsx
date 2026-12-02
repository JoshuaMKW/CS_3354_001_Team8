import { useEffect, useRef, useState } from 'react';
import type { ChatStep, ChatStepState } from '../../api/types';
import { collapsedSteps, formatMs, runSummary } from '../../lib/chatRun';

const STATE_LABEL: Record<ChatStepState, string> = {
  running: 'In progress',
  done: 'Done',
  failed: 'Failed',
  skipped: 'Skipped',
};

const ICON: Record<ChatStepState, string> = { running: '', done: '✓', failed: '✕', skipped: '–' };

/** Ticks every 100 ms while on, so a running step's clock counts up. */
function useNow(on: boolean): number {
  const [now, setNow] = useState(() => Date.now());
  useEffect(() => {
    if (!on) return;
    const t = setInterval(() => setNow(Date.now()), 100);
    return () => clearInterval(t);
  }, [on]);
  return now;
}

function StepRow({ step, elapsed }: { step: ChatStep; elapsed: number | undefined }) {
  // A failed step leads with its specific reasons; the generic message becomes a quiet footnote.
  const reasons = step.state === 'failed' && step.details && step.details.length > 0 ? step.details : undefined;
  return (
    <li className={`ai-step ai-step-${step.kind} is-${step.state}`}>
      <span key={step.state} className="ai-step-icon" aria-hidden="true">{ICON[step.state]}</span>
      <div className="ai-step-body">
        <div className="ai-step-head">
          <span className="ai-step-title">
            <span className="sr-only">{STATE_LABEL[step.state]}: </span>
            {step.title}
          </span>
          {elapsed !== undefined && <span className="ai-step-ms">{formatMs(elapsed)}</span>}
        </div>
        {step.thought && <p className="ai-step-thought">{step.thought}</p>}
        {reasons ? (
          <>
            <ul className="ai-step-reasons">
              {reasons.map((d, i) => <li key={i}>{d}</li>)}
            </ul>
            {step.detail && <p className="ai-step-detail">{step.detail}</p>}
          </>
        ) : (
          <>
            {step.detail && <p className="ai-step-detail">{step.detail}</p>}
            {step.details && step.details.length > 0 && (
              <ul className="ai-step-details">
                {step.details.map((d, i) => <li key={i}>{d}</li>)}
              </ul>
            )}
          </>
        )}
      </div>
    </li>
  );
}

/**
 * The assistant's steps. While the run is live every step shows and the running one counts up.
 * Once finished, the newest message keeps its steps open under a "5 steps · 8.2 s" toggle; older
 * ones fold to the toggle plus any failed steps. A click on the toggle wins over either default.
 */
export function RunTimeline({ steps, live, newest = false }: { steps: ChatStep[]; live: boolean; newest?: boolean }) {
  const [picked, setPicked] = useState<boolean | null>(null);
  const open = picked ?? newest;
  const firstSeen = useRef(new Map<number, number>());
  const now = useNow(live && steps.some((s) => s.state === 'running'));

  for (const s of steps) if (s.state === 'running' && !firstSeen.current.has(s.id)) firstSeen.current.set(s.id, Date.now());
  const elapsed = (s: ChatStep) =>
    s.state === 'running' ? (live ? Math.max(0, now - (firstSeen.current.get(s.id) ?? now)) : undefined) : s.ms;

  if (live) {
    return (
      <ol className="ai-steps" aria-label="Assistant steps">
        {steps.length === 0 ? (
          <li className="ai-step is-running">
            <span className="ai-step-icon" aria-hidden="true" />
            <div className="ai-step-body"><span className="ai-step-title">Starting…</span></div>
          </li>
        ) : (
          steps.map((s) => <StepRow key={s.id} step={s} elapsed={elapsed(s)} />)
        )}
      </ol>
    );
  }

  const shown = open ? steps : collapsedSteps(steps);
  return (
    <div className="ai-run">
      <button type="button" className="ai-run-toggle" aria-expanded={open} onClick={() => setPicked(!open)}>
        <span className="ai-run-chev" aria-hidden="true">▸</span>
        {runSummary(steps)}
      </button>
      {shown.length > 0 && (
        <ol className="ai-steps" aria-label="Assistant steps">
          {shown.map((s) => <StepRow key={s.id} step={s} elapsed={elapsed(s)} />)}
        </ol>
      )}
    </div>
  );
}
