// Unit checks for the Canvas course matcher.
// Run: node src/pages/schedule/create/canvas.check.mjs   (Node 22.18+/23.6+ strips the TS types)
import assert from 'node:assert/strict';
import { courseCodeFromLabel, matchCourse } from './canvas.ts';

let n = 0;
function check(name, fn) {
  fn();
  n++;
  console.log(`ok ${n} - ${name}`);
}

const courses = [
  { id: 'se', code: 'CS 3354' },
  { id: 'se-001', code: 'CS-3354-001' },
  { id: 'la', code: 'MATH 2418' },
  { id: 'none', code: '' },
];

check('a section label matches the most specific course code', () => {
  assert.equal(matchCourse('CS-3354-001', courses)?.id, 'se-001');
  assert.equal(matchCourse('CS-3354-002', courses)?.id, 'se');
});

check('spacing, dashes and case do not matter', () => {
  assert.equal(matchCourse('math2418.002', courses)?.id, 'la');
});

check('no match for another course, an empty label, or a course without a code', () => {
  assert.equal(matchCourse('CS-4485-001', courses), null);
  assert.equal(matchCourse('', courses), null);
  assert.equal(matchCourse('CS-33', [{ id: 'x', code: 'CS 3354' }]), null);
});

check('new course codes come from the label', () => {
  assert.equal(courseCodeFromLabel('CS-3354-001'), 'CS 3354');
  assert.equal(courseCodeFromLabel('hist_1301_010'), 'HIST 1301');
  assert.equal(courseCodeFromLabel('Intro to Biology'), 'Intro to Biology');
});

console.log(`${n} checks passed`);
