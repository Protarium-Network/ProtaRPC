# syntax=docker/dockerfile:1

FROM node:24-bookworm-slim AS build
WORKDIR /app

COPY package.json package-lock.json .npmrc ./
RUN npm ci

COPY . .

ARG SITE_URL
RUN test -n "$SITE_URL" || (echo "Build with SITE_URL set" && exit 1)

# The other values only have to exist while building.
RUN APP_ORIGIN="$SITE_URL" \
    SITE_URL="$SITE_URL" \
    APP_KEY="$(node -e "console.log(require('node:crypto').randomBytes(32).toString('base64url'))")" \
    JWT_KEY=build-only \
    DATABASE_URL=file:/tmp/build.db \
    DISCORD_CLIENT_ID=build-only \
    DISCORD_CLIENT_SECRET=build-only \
    npm run build

FROM build AS build-admin
ARG SITE_URL
# Same build-only values as the main build: build:admin loads server code that needs them (e.g. APP_KEY for encryption).
RUN APP_ORIGIN="$SITE_URL" \
    SITE_URL="$SITE_URL" \
    APP_KEY="$(node -e "console.log(require('node:crypto').randomBytes(32).toString('base64url'))")" \
    JWT_KEY=build-only \
    DATABASE_URL=file:/tmp/build.db \
    DISCORD_CLIENT_ID=build-only \
    DISCORD_CLIENT_SECRET=build-only \
    npm run build:admin

FROM build AS migrate
ENV NODE_ENV=production
RUN mkdir -p /data && chown node:node /data
USER node
CMD ["npm", "run", "db:migrate"]

FROM node:24-bookworm-slim AS runtime-base
WORKDIR /app

ENV NODE_ENV=production
ENV HOST=0.0.0.0
ENV PORT=3000

COPY package.json package-lock.json .npmrc ./
RUN npm ci --omit=dev --ignore-scripts && npm cache clean --force

RUN mkdir -p /data && chown node:node /data
USER node
EXPOSE 3000
CMD ["node", "build"]

FROM runtime-base AS admin
COPY --from=build-admin /app/build-admin ./build

FROM runtime-base AS runtime
COPY --from=build /app/build ./build
