// Types for the Cramberry REST API. Mirrors backend/API.md; keep the two in sync.

/** 3-letter English day name. Weekly ranges are in the student's local time. */
export type Day = 'Mon' | 'Tue' | 'Wed' | 'Thu' | 'Fri' | 'Sat' | 'Sun';

/** 24-hour "HH:MM" local time ("24:00" means midnight at the end of the day). */
export type HM = string;

/** ISO 8601 UTC timestamp, e.g. "2026-12-01T23:59:00Z". */
export type IsoUtc = string;

export interface TimeRange {
  day: Day;
  start: HM;
  end: HM;
}

/* ---------- Health ---------- */

export interface Health {
  status: 'ok' | 'degraded';
  database: boolean;
  ai: boolean;
}

/* ---------- Accounts ---------- */

export interface Student {
  id: string;
  name: string;
  email: string;
  utcOffsetMinutes: number;
  createdAt: IsoUtc;
}

export interface RegisterRequest {
  name: string;
  email: string;
  password: string;
  utcOffsetMinutes?: number;
}

export interface LoginRequest {
  email: string;
  password: string;
}

export interface AuthResponse {
  token: string;
  expiresAt: IsoUtc;
  student: Student;
}

export interface UpdateMeRequest {
  name?: string;
  utcOffsetMinutes?: number;
}

/* ---------- Courses ---------- */

/** A lecture meeting, or fixed study time the student gives the course. */
export type MeetingKind = 'lecture' | 'study';

/** Weekly, in the student's local time. The planner never schedules over it. */
export interface CourseMeeting extends TimeRange {
  kind: MeetingKind;
}

/** One course meeting as the server labels it ("CS 3354 lecture"), on every calendar payload. */
export interface ClassTime extends CourseMeeting {
  courseId: string;
  label: string;
}

export interface Course {
  id: string;
  name: string;
  code: string;
  term: string;
  meetings: CourseMeeting[];
}

export interface CourseInput {
  name?: string;
  code?: string;
  term?: string;
  /** Replaces the whole list. */
  meetings?: CourseMeeting[];
}

/* ---------- Tasks ---------- */

export type TaskType = 'assignment' | 'exam' | 'study' | 'other';
export type TaskStatus = 'NOT_STARTED' | 'IN_PROGRESS' | 'COMPLETED';
/** 1 high, 2 medium, 3 low. */
export type Priority = 1 | 2 | 3;

export interface Task {
  id: string;
  courseId: string | null;
  title: string;
  notes: string;
  type: TaskType;
  dueAt: IsoUtc;
  estimatedMinutes: number;
  priority: Priority;
  status: TaskStatus;
  completedAt: IsoUtc | null;
  createdAt: IsoUtc;
  /** Computed: not completed and dueAt is in the past. */
  overdue: boolean;
}

export interface CreateTaskRequest {
  title: string;
  /** "YYYY-MM-DD", "YYYY-MM-DDTHH:MM[:SS]" with optional Z. */
  dueAt: string;
  type?: TaskType;
  courseId?: string | null;
  estimatedMinutes?: number;
  priority?: Priority;
  status?: TaskStatus;
  notes?: string;
}

/** A deadline found in a Canvas calendar feed (POST /api/import/canvas/preview). Nothing is saved yet. */
export interface CanvasDeadlineDraft {
  uid: string;
  title: string;
  /** "CS-3354-001" from "Homework 5 [CS-3354-001]"; may be "". */
  courseLabel: string;
  dueAt: IsoUtc;
  kind: 'assignment' | 'exam';
  /** The item's page in Canvas; may be "". */
  url: string;
}

export interface CanvasPreview {
  deadlines: CanvasDeadlineDraft[];
  /** Left out because the student already has a deadline with that title and due time. */
  alreadyAdded: number;
}

/** Any POST field; send courseId: null to unlink. */
export type UpdateTaskRequest = Partial<CreateTaskRequest>;

export interface TaskFilters {
  courseId?: string;
  /** YYYY-MM-DD: due at or after 00:00 UTC that day. */
  from?: string;
  /** YYYY-MM-DD: due before 00:00 UTC that day. */
  to?: string;
  status?: TaskStatus;
  overdue?: boolean;
}

/* ---------- Weekly report ---------- */

export interface WeeklyReport {
  weekStart: IsoUtc;
  weekEnd: IsoUtc;
  completed: Task[];
  overdue: Task[];
  remaining: Task[];
  averageCompletionMinutes: number | null;
}

/* ---------- Preferences ---------- */

export interface Preferences {
  studyHours: TimeRange[];
  maxStudyMinutesPerDay: number;
  sessionMinutes: number;
  breakMinutes: number;
  personalTime: TimeRange[];
}

export interface PreferencesResponse {
  saved: boolean;
  preferences: Preferences;
}

export interface SavePreferencesResponse {
  message: string;
  preferences: Preferences;
}

/** Body of a 409 from PUT /api/settings/preferences (available as ApiError.body). */
export interface PreferenceConflictBody {
  error: string;
  conflicts: Array<TimeRange & { title: string; assignmentId: string }>;
}

/* ---------- AI ---------- */

export interface PlannedBlock extends TimeRange {
  title: string;
  assignmentId: string;
}

export interface GenerateResponse {
  engine: string;
  schedule: PlannedBlock[];
  warnings: string[];
}

/** One earlier turn sent with a chat message so the assistant can follow up. */
export interface ChatTurn {
  role: 'user' | 'assistant';
  text: string;
}

export interface ChatRequest {
  /** 1-2000 characters. */
  message: string;
  /** The server keeps the last 6. */
  history?: ChatTurn[];
}

/** 202 from POST /api/agent/chat: the run started on the server. */
export interface ChatStart {
  runId: string;
}

/** A step changes state at most once: running, then done, failed or skipped. */
export type ChatStepState = 'running' | 'done' | 'failed' | 'skipped';

/** One entry in a run's timeline, written by the server as the step starts and finishes. */
export interface ChatStep {
  /** 1, 2, 3... in order. */
  id: number;
  /** think = one model call; tool = one action on tasks or the schedule. */
  kind: 'think' | 'tool';
  title: string;
  state: ChatStepState;
  /** think steps: the model's own short note that came with its actions. */
  thought?: string;
  /** done: short outcome; failed: the error message. */
  detail?: string;
  /** failed: the error details. */
  details?: string[];
  /** Wall time once finished. */
  ms?: number;
}

/** GET /api/agent/chat/runs/{runId}. Steps are append-only. */
export interface ChatRun {
  status: 'running' | 'done' | 'failed';
  steps: ChatStep[];
  /** Set once status is not running (markdown-lite). */
  reply: string | null;
  touched: { tasks: boolean; schedule: boolean };
  /** Background re-plan this run queued (poll GET /api/agent/replans/{ticket}). */
  replanTicket: number | null;
}

/** How the background re-plan a task change queued turned out (GET /api/agent/replans/{ticket}). */
export type ReplanState = 'pending' | 'done' | 'skipped' | 'failed' | 'unknown';
export interface ReplanStatus {
  ticket: number;
  state: ReplanState;
  engine?: string;
  message?: string;
  details: string[];
}

export interface AgentRun {
  id: string;
  createdAt: IsoUtc;
  engine: string;
  ok: boolean;
  blockCount: number;
  details: string[];
}

/* ---------- Schedule ---------- */

export interface Block extends TimeRange {
  title: string;
  assignmentId: string;
  startsAt: IsoUtc;
  endsAt: IsoUtc;
}

export interface Schedule {
  /** The student's local Monday 00:00, in UTC. */
  weekStart: IsoUtc;
  utcOffsetMinutes: number;
  blocks: Block[];
  /** Every course's class times, sorted by day and time. */
  classes: ClassTime[];
}

export interface MoveBlockRequest {
  assignmentId: string;
  from: TimeRange;
  to: TimeRange;
  title?: string;
}

export interface RemoveBlockRequest extends TimeRange {
  assignmentId: string;
}

export interface BlocksResponse {
  blocks: Block[];
}

/* ---------- Schedule sharing ---------- */

/** A share the signed-in student created (POST and GET /api/schedule/shares). */
export interface OwnedShare {
  id: string;
  createdAt: IsoUtc;
  recipientId: string;
  recipientEmail: string;
}

/** A share sent to the signed-in student (GET /api/schedule/shared-with-me). */
export interface ReceivedShare {
  id: string;
  createdAt: IsoUtc;
  ownerId: string;
  ownerName: string;
  viewEndpoint: string;
}

/** GET /api/schedule/shared-with-me/{shareId}: the owner's current blocks, read-only. */
export interface SharedSchedule extends ReceivedShare {
  blocks: PlannedBlock[];
  /** The owner's class times, read live from their courses. */
  classes: ClassTime[];
}

/* ---------- Dashboard ---------- */

export interface Dashboard {
  student: Student;
  today: Day;
  hasPreferences: boolean;
  todaysBlocks: Block[];
  schedule: Block[];
  /** The whole week's class times; Home shows today's. */
  classes: ClassTime[];
  upcoming: Task[];
  overdue: Task[];
  counts: { notStarted: number; inProgress: number; completedThisWeek: number };
}

/* ---------- Notifications ---------- */

export interface NotificationSettings {
  enabled: boolean;
  email: boolean;
  desktop: boolean;
  sms: boolean;
  phoneNumber: string;
  deadlineReminders: boolean;
  deadlineLeadMinutes: number;
}

export interface SaveNotificationSettingsResponse {
  message: string;
  settings: NotificationSettings;
}

export type NotificationChannel = 'email' | 'desktop' | 'sms';

export interface AppNotification {
  id: string;
  channel: NotificationChannel;
  subject: string;
  body: string;
  sentAt: IsoUtc;
  read: boolean;
}

/* ---------- Errors ---------- */

export interface ErrorBody {
  error: string;
  details?: string[];
  [key: string]: unknown;
}
