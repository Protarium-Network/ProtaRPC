import { drizzle } from 'drizzle-orm/libsql';
import { createClient } from '@libsql/client';
import * as schema from './schema';
import { DATABASE_URL } from '$app/env/private';

if (!DATABASE_URL) throw new Error('DATABASE_URL is not set');

// The admin panel writes to the same file, so wait for each other instead of failing.
const client = createClient({ url: DATABASE_URL, timeout: 5000 });

export const db = drizzle(client, { schema });
