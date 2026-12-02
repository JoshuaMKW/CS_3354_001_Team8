import { test } from 'node:test';
import assert from 'node:assert/strict';
import { collapsedSteps, pollChatRun, runLink, runSummary } from './chatRun.ts';

const step = (id, state, extra = {}) => ({ id, kind: 'tool', title: `Step ${id}`, state, ...extra });
const run = (status, steps, extra = {}) => ({
  status, steps, reply: status === 'running' ? null : 'Done.', touched: { tasks: false, schedule: false }, replanTicket: null, ...extra,
});

/** A fake server: answers each GET with the next scripted response, on a clock that advances 400 ms per sleep. */
function fakeServer(responses, { cancelAfter = Infinity } = {}) {
  let clock = 0;
  let calls = 0;
  const seen = [];
  const deps = {
    get: async () => {
      const r = responses[Math.min(calls++, responses.length - 1)];
      if (r instanceof Error) throw r;
      return r;
    },
    onSnapshot: (snap) => seen.push(snap),
    sleep: async (ms) => { clock += ms; },
    now: () => clock,
    cancelled: () => calls > cancelAfter,
  };
  return { deps, seen, calls: () => calls };
}

const httpError = (status) => Object.assign(new Error(`HTTP ${status}`), { status });

test('a run is followed until it finishes, reporting each snapshot in order', async () => {
  const a = run('running', [step(1, 'running')]);
  const b = run('running', [step(1, 'done'), step(2, 'running')]);
  const c = run('done', [step(1, 'done'), step(2, 'done')], { touched: { tasks: true, schedule: true } });
  const { deps, seen } = fakeServer([a, b, c]);
  const end = await pollChatRun('r1', deps);
  assert.deepEqual(end, { kind: 'finished', run: c });
  assert.deepEqual(seen, [a, b, c]);
});

test('a run the server reports as failed still finishes with its reply', async () => {
  const failed = run('failed', [step(1, 'failed', { detail: 'Block overlaps a class', details: ['overlaps CS 3354 lecture'] })], { reply: 'I could not move it.' });
  const { deps } = fakeServer([failed]);
  assert.deepEqual(await pollChatRun('r1', deps), { kind: 'finished', run: failed });
});

test('an expired or unknown run (404) is lost, keeping the steps seen so far', async () => {
  const a = run('running', [step(1, 'done'), step(2, 'running')]);
  const { deps } = fakeServer([a, httpError(404)]);
  assert.deepEqual(await pollChatRun('r1', deps), { kind: 'lost', steps: a.steps });
});

test('network blips and 5xx are retried', async () => {
  const done = run('done', [step(1, 'done')]);
  const { deps } = fakeServer([new TypeError('fetch failed'), httpError(502), done]);
  assert.deepEqual(await pollChatRun('r1', deps), { kind: 'finished', run: done });
});

test('a run still going after the timeout ends as timed out with its latest steps', async () => {
  const a = run('running', [step(1, 'done'), step(2, 'running')]);
  const { deps, calls } = fakeServer([a]);
  const end = await pollChatRun('r1', deps, 2000);
  assert.deepEqual(end, { kind: 'timed-out', steps: a.steps });
  assert.ok(calls() >= 5 && calls() <= 7, `polled every 400 ms for 2 s, got ${calls()} calls`);
});

test('cancelling stops polling and reports nothing afterwards', async () => {
  const a = run('running', [step(1, 'running')]);
  const { deps, seen } = fakeServer([a], { cancelAfter: 2 });
  assert.equal(await pollChatRun('r1', deps), null);
  assert.equal(seen.length, 2);
});

test('the summary counts steps and adds up their times', () => {
  const steps = [400, 1200, 300, 5800, 500].map((ms, i) => step(i + 1, 'done', { ms }));
  assert.equal(runSummary(steps), '5 steps · 8.2 s');
  assert.equal(runSummary([step(1, 'done', { ms: 65_000 })]), '1 step · 1 min 5 s');
});

test('only failed steps stay visible when the timeline is collapsed', () => {
  const steps = [step(1, 'done'), step(2, 'failed'), step(3, 'skipped'), step(4, 'done')];
  assert.deepEqual(collapsedSteps(steps).map((s) => s.id), [2]);
});

test('the link points at the schedule when it changed, else the deadline list', () => {
  assert.deepEqual(runLink({ tasks: true, schedule: true }), { to: '/schedule', label: 'View Schedule' });
  assert.deepEqual(runLink({ tasks: true, schedule: false }), { to: '/', label: 'View deadlines' });
  assert.equal(runLink({ tasks: false, schedule: false }), undefined);
});
