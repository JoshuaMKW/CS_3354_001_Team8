import { test } from 'node:test';
import assert from 'node:assert/strict';
import { CLASS_KIND, KIND_OPTIONS, legendItems, meetingProblem, nextMeeting, withClassTime } from './classTimes.ts';

// Class times as the server sends them (GET /api/schedule `classes`), already labelled and sorted.
const classes = [
  { courseId: 'c1', label: 'CS 3354 lecture', kind: 'lecture', day: 'Mon', start: '10:00', end: '11:15' },
  { courseId: 'c1', label: 'CS 3354 lecture', kind: 'lecture', day: 'Wed', start: '10:00', end: '11:15' },
  { courseId: 'c1', label: 'CS 3354 study time', kind: 'study', day: 'Thu', start: '14:00', end: '16:00' },
];

const tokens = (className) => className.split(/\s+/).filter(Boolean);

test('class time is added to personal time without changing the saved preferences', () => {
  const prefs = { studyHours: [], maxStudyMinutesPerDay: 180, sessionMinutes: 60, breakMinutes: 15,
    personalTime: [{ day: 'Sat', start: '09:00', end: '12:00' }] };
  const merged = withClassTime(prefs, classes);
  assert.deepEqual(merged.personalTime, [
    { day: 'Sat', start: '09:00', end: '12:00' },
    { day: 'Mon', start: '10:00', end: '11:15' },
    { day: 'Wed', start: '10:00', end: '11:15' },
    { day: 'Thu', start: '14:00', end: '16:00' },
  ]);
  assert.equal(prefs.personalTime.length, 1);
});

test('lecture and study time are drawn with different block classes', () => {
  assert.notEqual(CLASS_KIND.lecture.block, CLASS_KIND.study.block);
  assert.notEqual(CLASS_KIND.lecture.swatch, CLASS_KIND.study.swatch);
  for (const k of KIND_OPTIONS) assert.ok(tokens(CLASS_KIND[k.value].block).includes('block'), k.value);
});

test('the study-time class never uses the study-block class name', () => {
  // .block.study is the pink planner block; a fixed study time must not look like one.
  assert.ok(!tokens(CLASS_KIND.study.block).includes('study'));
  assert.ok(!tokens(CLASS_KIND.study.swatch).includes('study'));
});

test('the legend lists every class kind first, with the swatch its blocks use', () => {
  const items = legendItems();
  assert.deepEqual(
    items.slice(0, KIND_OPTIONS.length),
    KIND_OPTIONS.map((k) => ({ swatch: CLASS_KIND[k.value].swatch, label: CLASS_KIND[k.value].legend })),
  );
  for (const k of KIND_OPTIONS) {
    assert.ok(tokens(CLASS_KIND[k.value].block).includes(CLASS_KIND[k.value].swatch), k.value);
  }
  assert.deepEqual(items.slice(KIND_OPTIONS.length).map((i) => i.label), ['Study block', 'Personal time']);
});

test('the legend shows Selected only when asked', () => {
  assert.ok(!legendItems().some((i) => i.label === 'Selected'));
  assert.deepEqual(legendItems({ selected: true }).slice(KIND_OPTIONS.length).map((i) => i.label),
    ['Study block', 'Selected', 'Personal time']);
});

test('the legend drops personal time when told to', () => {
  assert.deepEqual(legendItems({ personal: false }).slice(KIND_OPTIONS.length).map((i) => i.label), ['Study block']);
});

test('a meeting must end after it starts', () => {
  assert.equal(meetingProblem({ day: 'Mon', start: '10:00', end: '11:15', kind: 'lecture' }), null);
  assert.equal(meetingProblem({ day: 'Mon', start: '11:15', end: '10:00', kind: 'lecture' }), 'Class time must end after it starts');
  assert.equal(meetingProblem({ day: 'Mon', start: '10:00', end: '10:00', kind: 'study' }), 'Class time must end after it starts');
  assert.equal(meetingProblem({ day: 'Mon', start: '', end: '10:00', kind: 'study' }), 'Enter a start and an end time');
});

test('a new row repeats the last one two days later', () => {
  assert.deepEqual(nextMeeting([]), { day: 'Mon', start: '10:00', end: '11:00', kind: 'lecture' });
  assert.deepEqual(nextMeeting([{ day: 'Mon', start: '13:00', end: '14:15', kind: 'study' }]),
    { day: 'Wed', start: '13:00', end: '14:15', kind: 'study' });
  assert.equal(nextMeeting([{ day: 'Sat', start: '13:00', end: '14:15', kind: 'study' }]).day, 'Mon');
});
