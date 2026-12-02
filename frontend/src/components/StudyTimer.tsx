import { useEffect, useRef } from 'react';
// Study timer (FR-25) by Risha Mothukuru (RM): mountStudyTimer.mjs draws it and
// lib/studyTimer.mjs runs the countdown. This component mounts it on Home.
import { mountStudyTimer } from './mountStudyTimer.mjs';
import './StudyTimer.css';
import { useAuth } from '../auth/AuthContext';

export function StudyTimer() {
  const { student } = useAuth();
  const ref = useRef<HTMLDivElement>(null);
  useEffect(() => {
    if (!ref.current) return;
    return mountStudyTimer(ref.current, student?.id);
  }, [student?.id]);
  return <div ref={ref} className="panel study-timer" />;
}
