import { cloudflareTest, readD1Migrations } from "@cloudflare/vitest-plugin";
import { defineConfig } from "vitest/config";

export default defineConfig(async () => {
  const migrations = await readD1Migrations("./migrations");
  return {
    plugins: [
      cloudflareTest({
        wrangler: { configPath: "./wrangler.jsonc" },
        miniflare: {
          bindings: {
            TEST_MIGRATIONS: migrations,
            CATALOG_CACHE_SECONDS: "0", // every test seeds its own rows and must see them
            IP_SALT_KEY: "test-salt",
            VERDICT_HMAC: "test-hmac",
            TG_WEBHOOK_SECRET: "test-webhook",
            TG_BOT_TOKEN: "test-bot", // never used: the tests pass their own Outbound
            ADMIN_TG_ID: "4242",
            BACKUP_TG_ID: "5353",
          },
        },
      }),
    ],
    test: { setupFiles: ["./test/apply-migrations.ts"] },
  };
});
