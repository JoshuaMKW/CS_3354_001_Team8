// Matches Canvas course labels ("CS-3354-001") to the student's courses ("CS 3354").
// Pure functions with no imports, so `node create/canvas.check.mjs` can test them directly.

export interface CourseLike {
  id: string;
  code: string;
}

const squash = (text: string) => text.toUpperCase().replace(/[^A-Z0-9]/g, '');

/** The student's course whose code starts the label, preferring the longest (most specific) code. */
export function matchCourse<C extends CourseLike>(label: string, courses: readonly C[]): C | null {
  const key = squash(label);
  let best: C | null = null;
  for (const c of courses) {
    const code = squash(c.code);
    if (code.length >= 3 && key.startsWith(code) && (!best || code.length > squash(best.code).length)) best = c;
  }
  return best;
}

/** "CS-3354-001" -> "CS 3354", the code to give a new course made from a Canvas label. */
export function courseCodeFromLabel(label: string): string {
  const m = /^\s*([A-Za-z]{2,})[\s_-]*(\d{3,5}[A-Za-z]?)/.exec(label);
  return m ? `${m[1].toUpperCase()} ${m[2].toUpperCase()}` : label.trim();
}
