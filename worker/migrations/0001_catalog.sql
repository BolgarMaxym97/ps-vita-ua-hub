-- The catalog (docs/FILLING.md). Nothing here knows any particular game: a translation has
-- variants (one per game build the console may have), a variant has files (any number, each
-- from the game, from its update, or new). The CHECKs catch typos before a console sees them.

-- One row per translation, shown in the app as one entry.
CREATE TABLE translations (
  slug          TEXT    PRIMARY KEY CHECK (slug GLOB '[a-z0-9]*' AND slug NOT GLOB '*[^a-z0-9-]*' AND slug <> 'hub'),
  title         TEXT    NOT NULL,
  version       TEXT    NOT NULL CHECK (version GLOB '[0-9]*.[0-9]*.[0-9]*' AND version NOT GLOB '*[^0-9.]*'),
  released_at   TEXT,                            -- "2026-12-11"
  description   TEXT,
  changelog     TEXT,                            -- what changed in this version
  authors       TEXT,
  authors_url   TEXT,
  text_pct      INTEGER CHECK (text_pct BETWEEN 0 AND 100),      -- NULL: unknown
  textures_pct  INTEGER CHECK (textures_pct BETWEEN 0 AND 100),  -- NULL: unknown
  voice         INTEGER NOT NULL DEFAULT 0 CHECK (voice IN (0, 1)),  -- 1: has Ukrainian voice-over
  hint          TEXT,                            -- shown after install, e.g. "У налаштуваннях гри вибери English"
  min_app       TEXT,                            -- oldest Hub that can install it; NULL: any
  icon_sha256   TEXT    CHECK (length(icon_sha256) = 64),    -- <slug>/icon.png;   NULL: none
  banner_sha256 TEXT    CHECK (length(banner_sha256) = 64),  -- <slug>/banner.jpg; NULL: none
  published     INTEGER NOT NULL DEFAULT 0 CHECK (published IN (0, 1)),  -- 0: draft, not in the catalog
  updated_at    TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))
);

-- Up to six screenshots per translation: <slug>/shots/<position>.jpg, 960x544.
CREATE TABLE screenshots (
  slug     TEXT    NOT NULL REFERENCES translations (slug) ON DELETE CASCADE,
  position INTEGER NOT NULL CHECK (position BETWEEN 1 AND 6),
  sha256   TEXT    NOT NULL CHECK (length(sha256) = 64 AND sha256 NOT GLOB '*[^0-9a-f]*'),
  caption  TEXT,
  PRIMARY KEY (slug, position)
);

-- One row per game build a translation fits: title id + the APP_VER the console reports
-- (of the update if one is installed, else of the game). The app picks the row that matches.
CREATE TABLE variants (
  id        INTEGER PRIMARY KEY AUTOINCREMENT,
  slug      TEXT    NOT NULL REFERENCES translations (slug) ON DELETE CASCADE,
  title_id  TEXT    NOT NULL CHECK (length(title_id) = 9 AND title_id GLOB '[A-Z][A-Z][A-Z][A-Z][0-9][0-9][0-9][0-9][0-9]'),
  app_ver   TEXT    NOT NULL CHECK (length(app_ver) = 5 AND app_ver GLOB '[0-9][0-9].[0-9][0-9]'),
  region    TEXT    NOT NULL CHECK (region IN ('EU', 'US', 'JP', 'ASIA')),
  UNIQUE (slug, title_id, app_ver)
);

-- Every file a variant puts into ux0:rePatch/<title_id>/<path>.
--   delta: rebuilt on the console from the original (`source`: 'app' = the game, 'patch' = its
--          update) and the VCDIFF at `key`; src_* say which original it needs.
--   new:   a file the game does not have; `key` is the file itself, no src_*.
CREATE TABLE variant_files (
  variant_id  INTEGER NOT NULL REFERENCES variants (id) ON DELETE CASCADE,
  path        TEXT    NOT NULL CHECK (path NOT GLOB '/*' AND path NOT GLOB '*..*' AND path NOT GLOB '*\*'),
  kind        TEXT    NOT NULL CHECK (kind IN ('delta', 'new')),
  source      TEXT    CHECK (source IN ('app', 'patch')),
  src_size    INTEGER CHECK (src_size >= 0),
  src_sha256  TEXT    CHECK (length(src_sha256) = 64 AND src_sha256 NOT GLOB '*[^0-9a-f]*'),
  dst_size    INTEGER NOT NULL CHECK (dst_size >= 0),
  dst_sha256  TEXT    NOT NULL CHECK (length(dst_sha256) = 64 AND dst_sha256 NOT GLOB '*[^0-9a-f]*'),
  key         TEXT    NOT NULL UNIQUE,           -- R2: <slug>/<version>/<title_id>-<app_ver digits>/<path>[.vcdiff]
  size        INTEGER NOT NULL CHECK (size > 0),
  sha256      TEXT    NOT NULL CHECK (length(sha256) = 64 AND sha256 NOT GLOB '*[^0-9a-f]*'),
  PRIMARY KEY (variant_id, path),
  CHECK ((kind = 'delta') = (source IS NOT NULL AND src_size IS NOT NULL AND src_sha256 IS NOT NULL)),
  CHECK (kind = 'delta' OR (source IS NULL AND src_size IS NULL AND src_sha256 IS NULL))
);

CREATE INDEX variants_slug ON variants (slug);

-- The Hub's own releases, for self-update. Its files sit at hub/<version>/<path> in R2.
CREATE TABLE hub_releases (
  version     TEXT    PRIMARY KEY CHECK (version GLOB '[0-9]*.[0-9]*.[0-9]*' AND version NOT GLOB '*[^0-9.]*'),
  min_version TEXT    CHECK (min_version GLOB '[0-9]*.[0-9]*.[0-9]*' AND min_version NOT GLOB '*[^0-9.]*'),  -- older Hubs must update
  notes       TEXT,
  released_at TEXT,
  published   INTEGER NOT NULL DEFAULT 0 CHECK (published IN (0, 1))
);

-- Every file of a release, as it lies in app0: (eboot.bin, sce_sys/icon0.png, ...).
CREATE TABLE hub_files (
  version TEXT    NOT NULL REFERENCES hub_releases (version) ON DELETE CASCADE,
  path    TEXT    NOT NULL CHECK (path NOT GLOB '/*' AND path NOT GLOB '*..*' AND path NOT GLOB '*\*'),
  size    INTEGER NOT NULL CHECK (size >= 0),
  sha256  TEXT    NOT NULL CHECK (length(sha256) = 64 AND sha256 NOT GLOB '*[^0-9a-f]*'),
  PRIMARY KEY (version, path)
);
