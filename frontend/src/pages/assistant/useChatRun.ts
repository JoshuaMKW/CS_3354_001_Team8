import { useEffect, useRef, useState } from 'react';
import { getChatRun, startChat } from '../../api/client';
import type { ChatRequest, ChatRun } from '../../api/types';
import { pollChatRun, type RunEnd } from '../../lib/chatRun';

/** The run being followed: its chat and latest snapshot (null until the first one arrives). */
export interface LiveRun {
  chatId: string;
  run: ChatRun | null;
}

/** How a turn ended; "rejected" means the server never started a run (400, 503, offline). */
export type TurnEnd = RunEnd | { kind: 'rejected'; message: string };

const sleep = (ms: number) => new Promise<void>((r) => setTimeout(r, ms));

/**
 * Starts an assistant run and follows it. `live` is null when idle. When the run ends, onEnd gets
 * the outcome in the same render that clears `live`. Leaving the page stops the polling.
 */
export function useChatRun(onEnd: (chatId: string, end: TurnEnd) => void) {
  const [live, setLive] = useState<LiveRun | null>(null);
  const mounted = useRef(true);
  const onEndRef = useRef(onEnd);
  onEndRef.current = onEnd;

  useEffect(() => {
    mounted.current = true;
    return () => {
      mounted.current = false;
    };
  }, []);

  async function start(chatId: string, body: ChatRequest) {
    setLive({ chatId, run: null });
    let end: TurnEnd | null;
    try {
      const { runId } = await startChat(body);
      end = await pollChatRun(runId, {
        get: getChatRun,
        onSnapshot: (run) => setLive({ chatId, run }),
        sleep,
        now: Date.now,
        cancelled: () => !mounted.current,
      });
    } catch (e) {
      end = { kind: 'rejected', message: e instanceof Error ? e.message : 'The AI assistant is unavailable right now.' };
    }
    if (!mounted.current || !end) return;
    onEndRef.current(chatId, end);
    setLive(null);
  }

  return { live, start };
}
