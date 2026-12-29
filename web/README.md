# ProtaRPC server

A Node website with a SQLite database. Database and icons are kept in the Docker volume `protarpc_data`.

## Discord application

1. Create an application on the [Discord developer portal](https://discord.com/developers/applications).
2. Open **Getting Started** under **Discord Social SDK** and fill in the form, which enables the SDK. Signing in uses the scope `sdk.social_layer_presence`.
3. Under **OAuth2**, add the redirect `https://YOUR-DOMAIN/api/discord/callback`.
4. Copy the client ID and client secret. The secret belongs only in `.env`.

## Installing

```
cp .env.example .env
nano .env
docker compose up -d --build
```

The database is created and updated on every start. The server listens on `127.0.0.1:3001`; put a reverse proxy
with HTTPS in front of it, on the domain of `SITE_URL`.

- The address is built in. After changing `SITE_URL`, run `docker compose up -d --build` again and build the plugin for the new address.
- Discord has to be able to load the icons, so the site must be public.
- Keep a backup of `.env` and of the volume. Without `APP_KEY` the stored Discord tokens cannot be read.

## Updating

```
git pull
docker compose up -d --build
```

## Developing

Needs Node 24. Put `DATABASE_URL=file:local.db`, `APP_ORIGIN` and `SITE_URL` (both `http://localhost:5173`) in `.env`, next to
the values from `.env.example`.

```
npm ci
npm run db:migrate
npm run dev
```
