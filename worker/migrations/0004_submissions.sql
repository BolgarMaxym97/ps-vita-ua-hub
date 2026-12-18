-- Translations people upload through the website (src/submissions.ts). A submission lives in R2
-- under incoming/<id>/ until the moderator publishes or rejects it; the catalog never reads it.

CREATE TABLE submissions (
  id             TEXT    PRIMARY KEY CHECK (length(id) = 16 AND id NOT GLOB '*[^0-9a-f]*'),
  kind           TEXT    NOT NULL CHECK (kind IN ('new', 'update')),
  slug           TEXT    NOT NULL,
  -- reserved: waiting for the files; validating: files in, the GitHub Action checks them;
  -- review: waiting for the moderator; then published, rejected, failed (a check said no or never
  -- answered) or expired (the files never came).
  status         TEXT    NOT NULL CHECK (status IN ('reserved', 'validating', 'review', 'published', 'rejected', 'failed', 'expired')),
  -- patch: a translation package (src/validate/package.ts) uploaded here; vpk: a homebrew VPK by link
  format         TEXT    NOT NULL DEFAULT 'patch' CHECK (format IN ('patch', 'vpk')),
  vpk_url        TEXT    CHECK (vpk_url IS NULL OR ((vpk_url GLOB 'http://?*' OR vpk_url GLOB 'https://?*') AND length(vpk_url) <= 1000)),
  meta_json      TEXT    NOT NULL,               -- title, version, authors, ... as the form sent them, cleaned
  variants_json  TEXT    NOT NULL,               -- [{"tid": "PCSB00360", "app_ver": "01.01", "region": "EU"}]
  -- the package, or for a VPK the link's size as the Worker found it and the sha256 of nothing
  -- until the GitHub Action reads it
  patch_size     INTEGER NOT NULL CHECK (patch_size > 0),
  patch_sha256   TEXT    NOT NULL CHECK (length(patch_sha256) = 64),
  icon_size      INTEGER NOT NULL CHECK (icon_size > 0),
  icon_sha256    TEXT    NOT NULL CHECK (length(icon_sha256) = 64),
  banner_size    INTEGER NOT NULL CHECK (banner_size > 0),
  banner_sha256  TEXT    NOT NULL CHECK (length(banner_sha256) = 64),
  -- screenshots (optional, up to 6), in order: [{"size":..,"sha256":"..","caption":".."|null}]
  shots_json     TEXT    NOT NULL DEFAULT '[]',
  shots_size     INTEGER NOT NULL DEFAULT 0,
  web_size       INTEGER,                        -- the website's picture (box art); NULL: none
  web_sha256     TEXT,
  report_json    TEXT,                           -- what the checks found
  reject_reason  TEXT,                           -- shown to the author
  token_hash     TEXT    NOT NULL,               -- sha256 of the token only the author has
  email          TEXT,                           -- for the status letters; cleared once decided
  ip_hash        TEXT    NOT NULL,               -- HMAC of the IP with a key that changes daily: counts uploads per day, names nobody
  notified_at    TEXT,                           -- when the moderator's Telegram got it; NULL in review: the hourly Cron sends it again
  created_at     TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ', 'now')),
  updated_at     TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ', 'now')),
  expires_at     TEXT                            -- reserved / validating: when the Cron gives up on it
);

CREATE INDEX submissions_status ON submissions (status, expires_at);
CREATE INDEX submissions_ip ON submissions (ip_hash, created_at);
CREATE INDEX submissions_slug ON submissions (slug, status);

-- Who may send an update: the owner's email (lowercase), set when the moderator publishes their
-- first submission. The owner proves it with a code sent there (src/owner.ts). NULL: added by hand.
ALTER TABLE translations ADD COLUMN owner_email TEXT;

-- One code per translation at a time, for its owner's email. Sent: 15 minutes to type it in;
-- confirmed (verified_at): 3 hours to send the update. The hourly Cron removes the stale ones.
CREATE TABLE owner_codes (
  slug        TEXT    PRIMARY KEY REFERENCES translations (slug) ON DELETE CASCADE,
  code_hash   TEXT    NOT NULL CHECK (length(code_hash) = 64),
  attempts    INTEGER NOT NULL DEFAULT 0,
  sent_at     TEXT    NOT NULL,
  expires_at  TEXT    NOT NULL,
  verified_at TEXT
);

-- Codes sent per translation per day (UTC): caps the letters, so nobody spends Brevo's free daily
-- allowance on someone's inbox. The hourly Cron forgets the days gone by.
CREATE TABLE owner_code_sends (
  day  TEXT    NOT NULL,
  slug TEXT    NOT NULL,
  sent INTEGER NOT NULL,
  PRIMARY KEY (day, slug)
);

-- Letters the feedback form (src/feedback.ts) sent to translations' owners, per translation per day.
CREATE TABLE feedback_sends (
  day  TEXT    NOT NULL,
  slug TEXT    NOT NULL,
  sent INTEGER NOT NULL,
  PRIMARY KEY (day, slug)
);

-- What R2 holds outside incoming/, measured by the hourly Cron (src/quota.ts).
CREATE TABLE storage_usage (
  id          INTEGER PRIMARY KEY CHECK (id = 1),
  bytes       INTEGER NOT NULL,
  measured_at TEXT    NOT NULL
);

-- A homebrew program by link (submissions.format = 'vpk'): no variants, the VPK stays on its
-- author's server and /v1/f/<slug>/vpk/<version>.vpk streams it from vpk_url. vpk_title_id and
-- vpk_sha256 are what the GitHub Action read from it; link_broken_at: the daily check found the
-- link broken or changed, and the catalog hides it until it is whole again.
ALTER TABLE translations ADD COLUMN kind TEXT NOT NULL DEFAULT 'patch' CHECK (kind IN ('patch', 'vpk'));
ALTER TABLE translations ADD COLUMN vpk_url TEXT;
ALTER TABLE translations ADD COLUMN vpk_size INTEGER;
ALTER TABLE translations ADD COLUMN vpk_sha256 TEXT;
ALTER TABLE translations ADD COLUMN vpk_title_id TEXT;
ALTER TABLE translations ADD COLUMN link_broken_at TEXT;
ALTER TABLE translations ADD COLUMN link_checked_at TEXT;
