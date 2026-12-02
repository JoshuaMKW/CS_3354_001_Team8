import { useEffect, useRef, useState, type FormEvent, type KeyboardEvent } from 'react';
import { Link } from 'react-router-dom';
import { Layout, PageHead } from '../components/Layout';
import { useAuth } from '../auth/AuthContext';
import { ApiError, generateSchedule, listCourses } from '../api/client';
import type { ChatStep, ChatTurn, GenerateResponse } from '../api/types';
import { runLink } from '../lib/chatRun';
import { formatRange12 } from '../lib/time';
import { loadChats, newChatId, saveChats, titleFrom, type Chat, type ChatMessage } from './assistant/chatStore';
import { ReplanNote } from './assistant/ReplanNote';
import { RichText } from './assistant/RichText';
import { RunTimeline } from './assistant/RunTimeline';
import { useChatRun, type TurnEnd } from './assistant/useChatRun';
import './AIAssistant.css';

const MAX_LEN = 2000;
const GENERATE_PROMPT = 'Generate a schedule for me';
const NEXT_PROMPT = 'Tell me what I have to do next';
const HISTORY_TURNS = 6;
const GAVE_UP = "This is taking more than a minute, so I stopped waiting. Steps marked done above did happen; check your deadlines and schedule.";
const LOST = 'I lost track of this request. Check your deadlines and schedule to see what changed.';

interface Pending {
  chatId: string;
  label: string;
}

function describeGenerate(r: GenerateResponse): string {
  const n = r.schedule.length;
  const who = r.engine === 'local' ? 'the built-in planner' : r.engine;
  const lines = [`Done. I planned ${n} study task${n === 1 ? '' : 's'} for this week using ${who}.`];
  if (n) {
    lines.push('');
    for (const b of r.schedule) lines.push(`- ${b.day} ${formatRange12(b.start, b.end)}: ${b.title}`);
  }
  if (r.warnings.length) {
    lines.push('', 'Warnings:');
    for (const w of r.warnings) lines.push(`- ${w}`);
  }
  return lines.join('\n');
}

/** Where to look after a run we stopped following: only worth a link if an action finished. */
function linkAfter(steps: ChatStep[]): ChatMessage['link'] {
  return steps.some((s) => s.kind === 'tool' && s.state === 'done') ? { to: '/schedule', label: 'View Schedule' } : undefined;
}

function answerFor(end: Exclude<TurnEnd, { kind: 'rejected' }>): ChatMessage {
  const at = Date.now();
  if (end.kind === 'finished') {
    const { run } = end;
    const fallback = run.status === 'failed' ? 'Something went wrong before I could answer.' : 'Done.';
    return {
      role: 'assistant', text: run.reply ?? fallback, at, steps: run.steps, link: runLink(run.touched),
      replanTicket: run.replanTicket ?? undefined,
    };
  }
  return { role: 'assistant', text: end.kind === 'timed-out' ? GAVE_UP : LOST, at, steps: end.steps, link: linkAfter(end.steps) };
}

function relTime(ms: number): string {
  const mins = Math.round((Date.now() - ms) / 60000);
  if (mins < 1) return 'just now';
  if (mins < 60) return `${mins} min ago`;
  const h = Math.round(mins / 60);
  if (h < 24) return `${h} h ago`;
  return new Date(ms).toLocaleDateString('en-US', { month: 'short', day: 'numeric' });
}

export default function AIAssistant() {
  const { student } = useAuth();
  const studentId = student?.id ?? '';

  const [chats, setChats] = useState<Chat[]>(() => (studentId ? loadChats(studentId) : []));
  const [activeId, setActiveId] = useState<string | null>(() => chats[0]?.id ?? null);
  const [draft, setDraft] = useState('');
  const [pending, setPending] = useState<Pending | null>(null);
  const [error, setError] = useState<{ chatId: string | null; message: string } | null>(null);
  const [courseCode, setCourseCode] = useState<string | null>(null);
  const threadRef = useRef<HTMLDivElement>(null);
  const inputRef = useRef<HTMLTextAreaElement>(null);
  const agent = useChatRun((chatId, end) => {
    if (end.kind === 'rejected') setError({ chatId, message: end.message });
    else append(chatId, answerFor(end));
    inputRef.current?.focus();
  });

  useEffect(() => {
    if (studentId) saveChats(studentId, chats);
  }, [studentId, chats]);

  useEffect(() => {
    listCourses()
      .then((cs) => setCourseCode(cs.find((c) => c.code.trim())?.code.trim() ?? null))
      .catch(() => setCourseCode(null));
  }, []);

  const active = chats.find((c) => c.id === activeId) ?? null;
  const messages = active?.messages ?? [];
  const showPending = pending && pending.chatId === activeId;
  const live = agent.live && agent.live.chatId === activeId ? agent.live : null;
  const busyChatId = pending?.chatId ?? agent.live?.chatId ?? null;
  const busy = busyChatId !== null;
  const liveKey = live ? `${live.run?.steps.map((s) => s.state).join() ?? ''}|${live.run?.steps.length ?? 0}` : '';
  const visibleError = error && error.chatId === activeId ? error.message : null;

  // While Cramberry works, follow the running step at the bottom. Once a message lands, show as much of
  // it as fits without scrolling past its top, so a finished run's steps stay in view above the reply.
  const following = live !== null || !!showPending;
  useEffect(() => {
    const el = threadRef.current;
    if (!el) return;
    const newest = el.lastElementChild;
    if (following || !newest) {
      el.scrollTop = el.scrollHeight;
      return;
    }
    const top = newest.getBoundingClientRect().top - el.getBoundingClientRect().top + el.scrollTop;
    el.scrollTop = Math.min(el.scrollHeight - el.clientHeight, top - 4);
  }, [messages.length, following, liveKey, activeId]);

  /** Adds a message to a chat (creating it if needed) and moves it to the top of Recent chats. */
  function append(chatId: string, msg: ChatMessage) {
    setChats((list) => {
      const existing = list.find((c) => c.id === chatId);
      const updated: Chat = existing
        ? { ...existing, messages: [...existing.messages, msg], updatedAt: msg.at }
        : { id: chatId, title: titleFrom(msg.text), messages: [msg], updatedAt: msg.at };
      return [updated, ...list.filter((c) => c.id !== chatId)];
    });
  }

  function startTurn(text: string): string {
    const chatId = activeId ?? newChatId();
    setActiveId(chatId);
    setError(null);
    append(chatId, { role: 'user', text, at: Date.now() });
    return chatId;
  }

  function send(raw: string) {
    const text = raw.trim();
    if (!text || busy) return;
    if (text.length > MAX_LEN) {
      setError({ chatId: activeId, message: `Keep your message under ${MAX_LEN} characters.` });
      return;
    }
    setDraft('');
    const history: ChatTurn[] = messages.slice(-HISTORY_TURNS).map((m) => ({ role: m.role, text: m.text.slice(0, MAX_LEN) }));
    const chatId = startTurn(text);
    void agent.start(chatId, { message: text, history });
  }

  async function generate() {
    if (busy) return;
    const chatId = startTurn(GENERATE_PROMPT);
    setPending({ chatId, label: 'Building your schedule… this can take up to 10 seconds.' });
    try {
      const r = await generateSchedule();
      append(chatId, { role: 'assistant', text: describeGenerate(r), at: Date.now(), link: { to: '/schedule', label: 'View Schedule' } });
    } catch (e) {
      if (e instanceof ApiError && e.status === 422) {
        const details = e.details?.length ? `\n\n${e.details.map((d) => `- ${d}`).join('\n')}` : '';
        const needsPrefs = /preferences/i.test(e.message);
        append(chatId, {
          role: 'assistant',
          text: `I couldn't build a schedule: ${e.message}${details}`,
          at: Date.now(),
          link: needsPrefs ? { to: '/planner/settings', label: 'Set study settings' } : { to: '/schedule', label: 'View Schedule' },
        });
      } else {
        setError({ chatId, message: e instanceof Error ? e.message : 'Could not generate a schedule.' });
      }
    } finally {
      setPending(null);
    }
  }

  function newChat() {
    setActiveId(null);
    setDraft('');
    setError(null);
    inputRef.current?.focus();
  }

  function removeChat(id: string) {
    setChats((list) => list.filter((c) => c.id !== id));
    if (activeId === id) setActiveId(null);
    if (error?.chatId === id) setError(null);
  }

  function onSubmit(e: FormEvent) {
    e.preventDefault();
    send(draft);
  }

  function onKeyDown(e: KeyboardEvent<HTMLTextAreaElement>) {
    if (e.key === 'Enter' && !e.shiftKey && !e.nativeEvent.isComposing) {
      e.preventDefault();
      send(draft);
    }
  }

  const examPrompt = `Tell me about my ${courseCode ?? 'next'} exam`;
  const suggestions = [
    { text: GENERATE_PROMPT, note: 'Plans study tasks for your deadlines in your study hours.', run: () => void generate() },
    { text: NEXT_PROMPT, note: 'Picks the deadline to work on first and why.', run: () => send(NEXT_PROMPT) },
    { text: examPrompt, note: 'What is due, when, and how to prepare.', run: () => send(examPrompt) },
  ];

  return (
    <Layout>
      <PageHead
        crumb={['AI Assistant']}
        title="AI assistant"
        subtitle="Ask about your deadlines and schedule, or have Cramberry add deadlines, move study tasks and replan your week."
      />
      <main className="ai-grid">
        <aside className="panel ai-side" aria-label="Chats">
          <button type="button" className="btn primary ai-new" onClick={newChat}>
            + New chat
          </button>
          <div className="rowhead ai-recent-head">
            <h2>Recent chats</h2>
            <span className="req">Saved on this device</span>
          </div>
          {chats.length === 0 ? (
            <p className="hint">No chats yet.</p>
          ) : (
            <ul className="list ai-recent">
              {chats.map((c) => (
                <li key={c.id} className={c.id === activeId ? 'ai-current' : ''}>
                  <button type="button" className="ai-chatlink" onClick={() => { setActiveId(c.id); setError(null); }} aria-current={c.id === activeId ? 'true' : undefined}>
                    <span>{c.title}</span>
                    <small>{relTime(c.updatedAt)}</small>
                  </button>
                  <button type="button" className="linkish ai-del" onClick={() => removeChat(c.id)} aria-label={`Delete chat "${c.title}"`} disabled={busyChatId === c.id}>
                    Delete
                  </button>
                </li>
              ))}
            </ul>
          )}
        </aside>

        <section className="panel ai-main" aria-label="Conversation">
          <div className="ai-thread" ref={threadRef} aria-live="polite">
            {messages.length === 0 && !showPending && !live ? (
              <div className="ai-hello">
                <h2>Hello! What would you like to do today?</h2>
                <p className="hint">Try one of these to get started</p>
                <div className="ai-cards">
                  {suggestions.map((s) => (
                    <button key={s.text} type="button" className="ai-card" onClick={s.run} disabled={busy}>
                      <strong>{s.text}</strong>
                      <span className="ai-card-note">{s.note}</span>
                    </button>
                  ))}
                </div>
              </div>
            ) : (
              <>
                {messages.map((m, i) => (
                  <div key={i} className={`ai-msg ai-${m.role}`}>
                    <span className="ai-who">{m.role === 'user' ? 'You' : 'Cramberry'}</span>
                    <div className="ai-bubble">
                      {m.steps && m.steps.length > 0 && <RunTimeline steps={m.steps} live={false} newest={i === messages.length - 1} />}
                      {m.role === 'assistant' ? <RichText text={m.text} /> : <p>{m.text}</p>}
                      {m.link && (
                        <p className="ai-link">
                          <Link to={m.link.to} className="btn small ai-btnlink">{m.link.label}</Link>
                        </p>
                      )}
                      {m.replanTicket !== undefined && <ReplanNote ticket={m.replanTicket} at={m.at} />}
                    </div>
                  </div>
                ))}
                {live && (
                  <div className="ai-msg ai-assistant ai-live">
                    <span className="ai-who">Cramberry is working…</span>
                    <div className="ai-bubble" role="status">
                      <RunTimeline steps={live.run?.steps ?? []} live />
                    </div>
                  </div>
                )}
                {showPending && (
                  <div className="ai-msg ai-assistant">
                    <span className="ai-who">Cramberry</span>
                    <div className="ai-bubble ai-pending" role="status">{pending!.label}</div>
                  </div>
                )}
              </>
            )}
          </div>

          {visibleError && (
            <div className="alert ai-alert" role="alert">
              {visibleError}
              <div className="actions">
                <button type="button" className="btn small" onClick={() => setError(null)}>Dismiss</button>
              </div>
            </div>
          )}

          {messages.length > 0 && (
            <div className="ai-chips" aria-label="Suggestions">
              <button type="button" className="btn small soft" onClick={() => void generate()} disabled={busy}>{GENERATE_PROMPT}</button>
              <button type="button" className="btn small" onClick={() => send(NEXT_PROMPT)} disabled={busy}>{NEXT_PROMPT}</button>
            </div>
          )}

          <form className="ai-composer" onSubmit={onSubmit}>
            <label htmlFor="ai-input" className="sr-only">Message</label>
            <textarea
              id="ai-input"
              ref={inputRef}
              className="input"
              rows={2}
              maxLength={MAX_LEN}
              placeholder="Ask Cramberry anything..."
              value={draft}
              onChange={(e) => setDraft(e.target.value)}
              onKeyDown={onKeyDown}
            />
            <button type="submit" className="btn primary" disabled={!draft.trim() || busy}>
              Send
            </button>
          </form>
          <p className="ai-foot">
            <span>Enter sends, Shift+Enter adds a line. The assistant sees your deadlines, your schedule and the last few messages.</span>
            <span>{draft.length}/{MAX_LEN}</span>
          </p>
        </section>
      </main>
    </Layout>
  );
}
