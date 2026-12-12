-- One row per report from the app. No IP, no country: the Worker never reads them.
CREATE TABLE events (
  id                  INTEGER PRIMARY KEY AUTOINCREMENT,
  received_at         TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ', 'now')),
  install_id          TEXT    NOT NULL,  -- random, made on the console; shown on the Help screen
  event               TEXT    NOT NULL,  -- install | update | remove | error | hub_update
  app_version         TEXT    NOT NULL,  -- of the Hub
  model               TEXT,              -- PCH-1000, PCH-2000, VTE-1000
  system_version      TEXT,              -- firmware, "3.65"
  slug                TEXT,
  translation_version TEXT,
  title_id            TEXT,
  app_ver             TEXT,              -- of the game build it went to
  duration_ms         INTEGER,
  error_stage         TEXT,
  error_code          TEXT,
  error_detail        TEXT,
  log                 TEXT
);

CREATE INDEX events_install ON events (install_id, received_at);
CREATE INDEX events_received ON events (received_at);
CREATE INDEX events_slug ON events (slug, event);
