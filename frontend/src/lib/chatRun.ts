// Following an AI assistant run (POST /api/agent/chat, then GET /api/agent/chat/runs/{runId}).
// What the page shows comes from the latest ChatRun snapshot alone.

import type { ChatRun, ChatStep } from '../api/types';

export const POLL_MS = 400;
export const RUN_TIMEOUT_MS = 60_000;

/** How following a run ended. A finished run may still have status "failed"; its reply says why. */
export type RunEnd =
  | { kind: 'finished'; run: ChatRun }
  | { kind: 'timed-out'; steps: ChatStep[] }
  | { kind: 'lost'; steps: ChatStep[] };

export interface PollDeps {
  get: (runId: string) => Promise<ChatRun>;
  onSnapshot: (run: ChatRun) => void;
  sleep: (ms: number) => Promise<void>;
  now: () => number;
  cancelled: () => boolean;
}

function httpStatus(e: unknown): number | undefined {
  const s = (e as { status?: unknown } | null)?.status;
  return typeof s === 'number' ? s : undefined;
}

/**
 * Polls a run until it leaves "running", reporting every snapshot. A 4xx (expired, unknown or
 * someone else's run) ends it as lost; network blips and 5xx are retried until the deadline.
 * Returns null once cancelled, without reporting anything after that.
 */
export async function pollChatRun(runId: string, deps: PollDeps, timeoutMs = RUN_TIMEOUT_MS): Promise<RunEnd | null> {
  const t0 = deps.now();
  let steps: ChatStep[] = [];
  while (!deps.cancelled()) {
    try {
      const run = await deps.get(runId);
      if (deps.cancelled()) return null;
      steps = run.steps;
      deps.onSnapshot(run);
      if (run.status !== 'running') return { kind: 'finished', run };
    } catch (e) {
      const status = httpStatus(e);
      if (status !== undefined && status >= 400 && status < 500) return deps.cancelled() ? null : { kind: 'lost', steps };
    }
    if (deps.now() - t0 >= timeoutMs) return deps.cancelled() ? null : { kind: 'timed-out', steps };
    await deps.sleep(POLL_MS);
  }
  return null;
}

/** "0.4 s", "8.2 s", "1 min 5 s". */
export function formatMs(ms: number): string {
  if (ms < 59_950) return `${(ms / 1000).toFixed(1)} s`;
  const s = Math.round(ms / 1000);
  return `${Math.floor(s / 60)} min ${s % 60} s`;
}

/** The collapsed timeline's label, e.g. "5 steps · 8.2 s". Steps run one after another, so their times add up. */
export function runSummary(steps: ChatStep[]): string {
  const total = steps.reduce((sum, s) => sum + (s.ms ?? 0), 0);
  return `${steps.length} step${steps.length === 1 ? '' : 's'} · ${formatMs(total)}`;
}

/** Steps that stay visible when the timeline is collapsed. */
export function collapsedSteps(steps: ChatStep[]): ChatStep[] {
  return steps.filter((s) => s.state === 'failed');
}

/** Where to look at what a run changed: the schedule wins over the deadline list. */
export function runLink(touched: ChatRun['touched']): { to: string; label: string } | undefined {
  if (touched.schedule) return { to: '/schedule', label: 'View Schedule' };
  if (touched.tasks) return { to: '/', label: 'View deadlines' };
  return undefined;
}
