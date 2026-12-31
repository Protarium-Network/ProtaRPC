# ProtaRPC server

A Node website with a SQLite database. Database and icons are kept in the Docker volume `protarpc_data`.

## Discord Developer Portal

### 1. Create the application

1. Create a team on the [Teams page](https://discord.com/developers/teams), so more than one person can manage the application.
2. Create an application on the [Applications page](https://discord.com/developers/applications). Name it `ProtaRPC` and assign it to the team.
3. Under **General Information**, add the ProtaRPC logo as icon. People see the name and icon when they sign in.

### 2. Set up OAuth2

Open **OAuth2** in the menu on the left.

1. Under **Redirects**, add exactly this address and save:

   ```
   https://rpc.example.com/api/discord/callback
   ```

2. Leave **Public Client** off. Discord's own guide turns it on to get started quickly, but ProtaRPC has a server that keeps the secret.
3. Copy the **Client ID** to `DISCORD_CLIENT_ID` in `.env`.
4. Create a **Client Secret** and put it in `DISCORD_CLIENT_SECRET` in `.env`. Never share it or put it on GitHub. If it leaks, reset it here,
   change `.env` and run `docker compose up -d`.

### 3. Enable the Social SDK

Open **Getting Started** under **Discord Social SDK** in the menu on the left. Fill the form in truthfully, as a hobby project:

| Question | Answer |
| --- | --- |
| Company Name | The name of your group |
| Team Location, Full Name, Role | Your own |
| Work Email | An address you really read |
| Game website URL | `https://rpc.example.com` (optional) |
| Estimated DAU range | The lowest choice, or empty when it is not launched yet |
| Do you have a publisher? | No, the game is self-published |
| Platforms | Only **Steam Deck/Linux** |

Wii U is not in the list of platforms. Linux fits best, because the server is the part that talks to Discord. Do not choose Windows, iOS/Android
or the consoles. If there is room for a description:

> A free, non-commercial plugin that shows what you are playing on your Wii U as Discord Rich Presence.

Press **Submit**. Nothing has to be downloaded: ProtaRPC only needs the access.

### 4. Check

- The redirect is saved and matches `SITE_URL`, with `https`.
- **Public Client** is off.
- **Downloads** under **Discord Social SDK** shows files, which means the SDK is enabled.

ProtaRPC asks for the scopes `openid`, `identify` and `sdk.social_layer_presence`. It does not use chat, voice or lobbies, so there is no need to
apply for higher limits. No bot and no uploaded Rich Presence pictures are needed either.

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

## HTTPS

Use a certificate that everyone trusts, such as one from Let's Encrypt. If your domain is at Cloudflare with **DNS only**, a
Cloudflare Origin certificate does not work. A self-signed certificate does not work either.

Example for nginx:

```nginx
server {
    listen 443 ssl;
    server_name rpc.example.com;

    ssl_certificate     /etc/letsencrypt/live/rpc.example.com/fullchain.pem;
    ssl_certificate_key /etc/letsencrypt/live/rpc.example.com/privkey.pem;

    location / {
        proxy_pass http://127.0.0.1:3001;
        proxy_set_header Host $host;
        proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
        proxy_set_header X-Forwarded-Proto $scheme;
    }
}
```

The plugin needs the `Authorization` and `Origin` headers, so pass them on unchanged. Do not put a bot check in front of the site:
the plugin and Discord cannot pass it.

## Checking

| Address | Expected |
| --- | --- |
| `/login` | The website, without a certificate warning |
| `/home.png` | The picture of the Wii U Menu |
| `/api/wiiu/titles/000500001010EC00` | JSON with Mario Kart 8, so Nintendo's server can be reached |

## Solving problems

| Problem | Look at |
| --- | --- |
| The server does not start | `docker compose logs migrate web` |
| The plugin gets a `403` | `SITE_URL` has to be exactly the `SERVER_URL` of the plugin. Rebuild after changing it |
| Discord refuses signing in | The redirect has to match exactly, and the Social SDK has to be enabled |
| Signed in, but nothing on Discord | The lines with `[DiscordAuth]` in `docker compose logs web` |

Never run `docker compose down -v`: it deletes the database and the icons.

## Wii games from Protag

In Wii mode the plugin cannot run. RiftWii, USB Loader GX and WiiFlow report every game they start to
[Protag](https://github.com/Protarium-Network/protag), and Protag can pass that on:

1. Put the same random value in `PROTAG_SECRET` here and in `PROTARPC_SECRET` of Protag.
2. Set `PROTARPC_URL` of Protag to this server.
3. Run `docker compose up -d` for both.

The icon of a game comes from [SteamGridDB](https://www.steamgriddb.com) when `STEAMGRIDDB_API_KEY` is in `.env`. Otherwise, or
when there is no square picture for it, the server makes one of the cover from [libretro](https://thumbnails.libretro.com) or
GameTDB. It does so once and keeps it with the other icons. Without a cover Discord shows the disc.
`node scripts/wii-covers.mjs` updates the list of covers.

It works for players who signed in on both sites with the same Discord account. The game stays until the player is back in the
Wii U Menu, until Protag says that it ended, or for at most 3 hours.

Wii games from the Wii U Menu report every 30 seconds that the console is still on (see `wiiu/alive`). They cannot use https, so
this goes to `http://<Protag>/wii?alive=<ID>`, and Protag passes it on to `/api/protag`. After the first sign the status ends 1.5 to
2 minutes after the last one. This also works for games that RiftWii or a USB loader starts on a Wii U with
the plugin: the console tells its ID before it goes into Wii mode. Without any sign it stays for at most 3 hours.

Homebrew apps and the Wii Menu can add what they are: `&app=usbloader_gx` (the folder of the app), `&app=@00000002` (the title ID of
a channel) or `&app=?` (unknown homebrew). Discord then shows that app, until 1.5 to 2 minutes after its last sign. Names come from
the [Open Shop Channel](https://oscwii.org) (`node scripts/wii-apps.mjs` updates that list) and icons from `static`, SteamGridDB or
the logo of the app. The admin panel can change both.

## Admin panel

An internal website to choose how games and homebrew look on Discord:

- add games that Nintendo does not know
- change a wrong name or icon
- give homebrew another name, author or icon

It is a separate container that shares the database and icons with the public server. **Never add it to the public nginx or Caddy**: whoever gets in can change what everybody's Discord shows. Reach it through a private network such as Tailscale.

1. Add this to `.env`. The password needs at least 16 characters; `openssl rand -hex 16` makes a good one.

   ```
   COMPOSE_PROFILES=admin
   ADMIN_PASSWORD=
   ```

2. Run `docker compose up -d --build`. The other containers keep working the same way.
3. Point the private proxy at the service **`admin`**, port **`3000`**, on the Docker network. On the server itself it is at `127.0.0.1:3002` (change that with `ADMIN_PORT_ON_HOST`).
4. The proxy has to keep the `Host` header and send `X-Forwarded-Proto`. `tailscale serve` does both. Otherwise saving fails with "Cross-site POST form submissions are forbidden".
5. Open it and sign in. The user name can be anything, the password is `ADMIN_PASSWORD`.

A change shows on Discord at the next update from the console, within about half a minute.

| Problem | Solution |
| --- | --- |
| The `admin` container keeps restarting | `ADMIN_PASSWORD` is empty or shorter than 16 characters |
| Homebrew keeps its own name | The first field has to be the exact name Discord shows for it |

## Names and icons of installed homebrew

Nintendo does not know installed homebrew, so each console sends its own name and icon. To give everybody the same ones, put your
Discord user ID in `TRUSTED_DISCORD_IDS` in `.env` and run `docker compose up -d`. Then start the title once on your console.
From then on everybody who plays it gets your name and icon, and it shows up in the admin panel. What other consoles have is ignored.

To copy your ID, turn on **Developer Mode** in Discord under **Advanced**, right-click your name and choose **Copy User ID**.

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
