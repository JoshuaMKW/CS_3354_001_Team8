// Course class times (lectures and fixed study time) on the calendars and in the edit rules.
// Type-only imports, so `node --test` can load this file directly.

import type { CourseMeeting, Day, MeetingKind, Preferences, TimeRange } from '../api/types';

const DAYS: readonly Day[] = ['Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat', 'Sun'];

export const KIND_OPTIONS: { value: MeetingKind; label: string }[] = [
  { value: 'lecture', label: 'Lecture' },
  { value: 'study', label: 'Study' },
];

/**
 * How each kind of class time is drawn. `swatch` is also a class on the block, so the legend and
 * the calendars can't drift apart. Never `study`: .block.study is the pink planner block.
 */
export const CLASS_KIND: Record<MeetingKind, { block: string; swatch: string; legend: string }> = {
  lecture: { block: 'block class-lecture', swatch: 'class-lecture', legend: 'Lecture' },
  study: { block: 'block class-study', swatch: 'class-study', legend: 'Fixed study time' },
};

export interface LegendItem {
  swatch: string;
  label: string;
}

/** The calendar legend: class kinds, then study blocks, the selected block (Edit) and personal time. */
export function legendItems({ selected = false, personal = true }: { selected?: boolean; personal?: boolean } = {}): LegendItem[] {
  return [
    ...KIND_OPTIONS.map((k) => ({ swatch: CLASS_KIND[k.value].swatch, label: CLASS_KIND[k.value].legend })),
    { swatch: 'swatch-study', label: 'Study block' },
    ...(selected ? [{ swatch: 'swatch-selected', label: 'Selected' }] : []),
    ...(personal ? [{ swatch: 'swatch-personal', label: 'Personal time' }] : []),
  ];
}

function minutes(hm: string): number {
  const m = /^(\d{1,2}):(\d{2})$/.exec(hm.trim());
  return m ? Number(m[1]) * 60 + Number(m[2]) : NaN;
}

export const classKey = (r: TimeRange) => `${r.day}|${r.start}|${r.end}`;

/** The preferences the planner applies: class times count as personal time, as on the server. */
export function withClassTime(prefs: Preferences, classes: TimeRange[]): Preferences {
  return { ...prefs, personalTime: [...prefs.personalTime, ...classes.map(({ day, start, end }) => ({ day, start, end }))] };
}

/** Why a meeting can't be saved, or null. The same rule the server applies. */
export function meetingProblem(m: CourseMeeting): string | null {
  const start = minutes(m.start);
  const end = minutes(m.end);
  if (Number.isNaN(start) || Number.isNaN(end)) return 'Enter a start and an end time';
  if (start >= end || end > 1440) return 'Class time must end after it starts';
  return null;
}

/** A new editor row: the last row two days later (Mon to Wed, for a MWF class), or Mon 10 to 11 am. */
export function nextMeeting(rows: CourseMeeting[]): CourseMeeting {
  const last = rows[rows.length - 1];
  if (!last) return { day: 'Mon', start: '10:00', end: '11:00', kind: 'lecture' };
  return { ...last, day: DAYS[(DAYS.indexOf(last.day) + 2) % 7] };
}
