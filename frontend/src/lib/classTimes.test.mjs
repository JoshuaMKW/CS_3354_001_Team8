import { test } from 'node:test';
import assert from 'node:assert/strict';
import { classBlocks, meetingProblem, nextMeeting, withClassTime } from './classTimes.ts';

const se = {
  id: 'c1', name: 'Software Engineering', code: 'CS 3354', term: '',
  meetings: [
    { day: 'Wed', start: '10:00', end: '11:15', kind: 'lecture' },
    { day: 'Mon', start: '10:00', end: '11:15', kind: 'lecture' },
    { day: 'Thu', start: '14:00', end: '16:00', kind: 'study' },
  ],
};
const noCode = { id: 'c2', name: 'Ethics', code: '', term: '', meetings: [{ day: 'Mon', start: '09:00', end: '09:50', kind: 'lecture' }] };

test('class blocks are labelled with the course and kind, in week order', () => {
  assert.deepEqual(
    classBlocks([se, noCode]).map((b) => `${b.day} ${b.start} ${b.label}`),
    ['Mon 09:00 Ethics · Lecture', 'Mon 10:00 CS 3354 · Lecture', 'Wed 10:00 CS 3354 · Lecture', 'Thu 14:00 CS 3354 · Study'],
  );
});

test('class time is added to personal time without changing the saved preferences', () => {
  const prefs = { studyHours: [], maxStudyMinutesPerDay: 180, sessionMinutes: 60, breakMinutes: 15,
    personalTime: [{ day: 'Sat', start: '09:00', end: '12:00' }] };
  const merged = withClassTime(prefs, classBlocks([se]));
  assert.deepEqual(merged.personalTime, [
    { day: 'Sat', start: '09:00', end: '12:00' },
    { day: 'Mon', start: '10:00', end: '11:15' },
    { day: 'Wed', start: '10:00', end: '11:15' },
    { day: 'Thu', start: '14:00', end: '16:00' },
  ]);
  assert.equal(prefs.personalTime.length, 1);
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
