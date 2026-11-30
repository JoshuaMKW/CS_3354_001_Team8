// The browser checks run on a temporary account that they delete when they finish,
// so they never change the demo account (student@cramberry.test) that people sign in with.
export const PASSWORD = 'Cramberry123';

// Registers a new student with an address no one else uses. Call remove() in a finally block.
export async function createTempUser(base, { name = 'Test Student', utcOffsetMinutes = -360 } = {}) {
  const email = `temp-${Date.now()}-${Math.random().toString(36).slice(2, 8)}@cramberry.test`;
  const call = async (method, path, body, token) => {
    const r = await fetch(`${base}${path}`, {
      method,
      headers: { 'Content-Type': 'application/json', ...(token ? { Authorization: `Bearer ${token}` } : {}) },
      body: body ? JSON.stringify(body) : undefined,
    });
    const text = await r.text();
    return { status: r.status, body: text ? JSON.parse(text) : null };
  };
  const res = await call('POST', '/api/auth/register', { name, email, password: PASSWORD, utcOffsetMinutes });
  if (res.status >= 300) throw new Error(`register -> ${res.status} ${JSON.stringify(res.body)}`);
  const { token, student } = res.body;
  const remove = async () => {
    const del = await call('DELETE', '/api/users/me', { password: PASSWORD }, token);
    if (del.status >= 300) console.error(`could not delete the temporary account ${email}: ${del.status}`);
  };
  return { name, email, password: PASSWORD, token, student, remove };
}
