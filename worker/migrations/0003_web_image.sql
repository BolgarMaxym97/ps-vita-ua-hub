-- A translation's picture for the website: the game's box art or similar, JPEG or PNG, much
-- sharper than the banner the console shows. Optional; the site falls back to the banner.
-- The file lives at <slug>/web.<jpg|png>. The app does not read it.
ALTER TABLE translations ADD COLUMN web_image_sha256 TEXT CHECK (web_image_sha256 IS NULL OR (length(web_image_sha256) = 64 AND web_image_sha256 NOT GLOB '*[^0-9a-f]*'));
ALTER TABLE translations ADD COLUMN web_image_type TEXT CHECK (web_image_type IN ('jpg', 'png'));
