import { getSchedule, listTasks, moveBlock, removeBlock, request } from '../../api/client';
import type { Block, BlocksResponse, Day, TimeRange } from '../../api/types';
import { DAYS, formatRange12 } from '../../lib/time';

export const isScheduleEdit = /^(?:(?:please|can you|could you)\s+)*(?:delete|remove|move|reschedule|rename|add|create)\b/i;
const clockPattern = '(\\d{1,2}(?::\\d{2})?\\s*(?:am|pm)?)';
const normalize = (text: string) => text.trim().replace(/^["']|["']$/g, '').toLowerCase();
const dayOf = (text: string) => DAYS.find(day => day.toLowerCase() === text.slice(0, 3).toLowerCase());
const label = (block: Block) => `${block.title} on ${block.day} ${formatRange12(block.start, block.end)}`;

function minutes(value: string): number | undefined {
  const hit = /^(\d{1,2})(?::(\d{2}))?\s*(am|pm)?$/i.exec(value.trim());
  if (!hit) return;
  const hour = Number(hit[1]);
  const minute = Number(hit[2] || 0);
  if (minute > 59 || (hit[3] ? hour < 1 || hour > 12 : hour > 24) || (hour === 24 && minute !== 0)) return;
  return (hit[3] ? hour % 12 + (/pm/i.test(hit[3]) ? 12 : 0) : hour) * 60 + minute;
}

function range(text: string): TimeRange | undefined {
  const hit = new RegExp(`^([a-z]+)\\s+(?:from\\s+|at\\s+)?${clockPattern}\\s*(?:-|–|to)\\s*${clockPattern}$`, 'i').exec(text.trim());
  if (!hit) return;
  const day = dayOf(hit[1]);
  const start = minutes(hit[2]);
  const end = minutes(hit[3]);
  if (!day || start === undefined || end === undefined || start >= end) return;
  const display = (n: number) => `${String(Math.floor(n / 60)).padStart(2, '0')}:${String(n % 60).padStart(2, '0')}`;
  return { day, start: display(start), end: display(end) };
}

function matchBlocks(blocks: Block[], raw: string): Block[] {
  const selector = raw.replace(/^(?:the\s+)?(?:study\s+)?block(?:\s+for)?\s+/i, '').replace(/\s+(?:study\s+)?block$/i, '');
  const hit = new RegExp(`^(.+?)\\s+on\\s+([a-z]+)(?:\\s+at\\s+${clockPattern})?$`, 'i').exec(selector);
  const title = normalize(hit?.[1] ?? selector);
  const day: Day | undefined = hit ? dayOf(hit[2]) : undefined;
  const start = hit?.[3] ? minutes(hit[3]) : undefined;
  if (hit && (!day || (hit[3] && start === undefined))) return [];
  const filtered = blocks.filter(b => (!day || b.day === day) && (start === undefined || minutes(b.start) === start));
  const exact = filtered.filter(b => normalize(b.title) === title);
  return exact.length ? exact : filtered.filter(b => title.length >= 2 && normalize(b.title).includes(title));
}

export async function editScheduleFromChat(text: string): Promise<string> {
  const command = text.trim().replace(/^(?:(?:please|can you|could you)\s+)+/i, '').replace(/[?.]$/, '');
  const add = /^(?:add|create)\s+(?:(?:a\s+)?(?:study\s+)?block\s+for\s+)?(.+?)\s+on\s+(.+)$/i.exec(command);
  if (add) {
    const time = range(add[2]);
    if (!time) return 'Give the day and both times, for example “Add Algebra on Friday from 4pm to 5pm.”';
    const title = normalize(add[1]);
    const tasks = (await listTasks()).filter(t => t.status !== 'COMPLETED' && normalize(t.title).includes(title));
    const exact = tasks.filter(t => normalize(t.title) === title);
    const matches = exact.length ? exact : tasks;
    if (matches.length !== 1) return matches.length
      ? 'More than one task matches. Use a unique task title to add its block.'
      : 'I couldn’t find that unfinished task. Add it in Create Schedule, then ask me to schedule a block for it.';
    await request<BlocksResponse>('POST', '/api/schedule/blocks', { body: { ...time, assignmentId: matches[0].id } });
    return `Added ${matches[0].title} on ${time.day} ${formatRange12(time.start, time.end)}.`;
  }

  const remove = /^(?:delete|remove)\s+(.+)$/i.exec(command);
  const edit = /^(move|reschedule|rename)\s+(.+?)\s+to\s+(.+)$/i.exec(command);
  if (!remove && !edit) return 'Specify one block, for example “Delete Algebra on Friday at 4pm” or “Move Algebra to Friday from 4pm to 5pm.”';
  const { blocks } = await getSchedule();
  const matches = matchBlocks(blocks, remove?.[1] ?? edit![2]);
  if (!matches.length) return 'I couldn’t find that block on your current schedule. Use its title, day, and start time.';
  if (matches.length > 1) {
    return `More than one block matches. Include the day and start time:\n${matches.slice(0, 8).map(b => '- '+label(b)).join('\n')}`;
  }
  const block = matches[0];
  if (remove) {
    await removeBlock(block);
    return `Removed ${label(block)}. The underlying task is still on your task list.`;
  }
  const rename = edit![1].toLowerCase() === 'rename';
  const to = rename ? block : range(edit![3]);
  if (!to) return 'Give the new day and both times, for example “Move Algebra to Friday from 4pm to 5pm.”';
  const from = { day: block.day, start: block.start, end: block.end };
  await moveBlock({ assignmentId: block.assignmentId, from, to, title: rename ? edit![3].trim() : undefined });
  return rename ? `Renamed ${block.title} to ${edit![3].trim()}.` : `Moved ${block.title} to ${to.day} ${formatRange12(to.start, to.end)}.`;
}
