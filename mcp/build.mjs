// One file with everything inside: the website serves it (worker/web/mcp-file.ts) and authors' agents
// run it with `node -e "fetch(...).then(eval)"`, so it is one plain script, not a module. The checks
// and the package builder come from ../worker: the same code the website and the GitHub Action run.
import { existsSync, readdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { build } from "esbuild";

const here = import.meta.dirname;
const { version } = JSON.parse(readFileSync(join(here, "package.json"), "utf8"));

rmSync(join(here, "dist"), { recursive: true, force: true });
const bundle = (entry, define, js, more) =>
  build({
    absWorkingDir: here,
    entryPoints: [entry],
    bundle: true,
    platform: "node",
    target: "node20",
    format: "iife",
    alias: { fflate: join(here, "node_modules/fflate") },
    define,
    banner: { js },
    metafile: true,
    logLevel: "warning",
    ...more,
  });

// The worker thread's script goes into the main one as a string. The wasm module in it asks for its
// own address, and a script run from a string has none: any real path does.
const thread = await bundle(
  "src/thread.ts",
  { "import.meta.url": "__here" },
  'var __here = require("node:url").pathToFileURL(process.execPath).href;',
  // import() inside a script from a string depends on the Node version; require() does not
  { write: false, outfile: "thread.cjs", supported: { "dynamic-import": false } },
);
const main = await bundle(
  "src/index.ts",
  { __VERSION__: JSON.stringify(version), __THREAD__: JSON.stringify(thread.outputFiles[0].text) },
  `// ps-vita-ua-hub-mcp ${version}. Licences of what is inside: /downloads/ps-vita-ua-hub-mcp-licenses.txt`,
  { outfile: "dist/index.cjs" },
);
const inputs = [thread, main].flatMap((b) => Object.keys(b.metafile.inputs));

// The licences of what went inside.
const packages = new Set(inputs.flatMap((p) => /^(.*node_modules\/(?:@[^/]+\/)?[^/]+)\//.exec(p)?.[1] ?? []));
const texts = [...packages].sort().map((dir) => {
  const { name, version, license } = JSON.parse(readFileSync(join(here, dir, "package.json"), "utf8"));
  const file = existsSync(join(here, dir)) && readdirSync(join(here, dir)).find((f) => /^licen[cs]e/i.test(f));
  return `${name} ${version} (${license})\n\n${file ? readFileSync(join(here, dir, file), "utf8").trim() : ""}`;
});
// xdelta3 is inside worker/web/src/builder/xdwasm.mjs, compiled to WebAssembly.
texts.push(`xdelta3 (Apache-2.0)\n\n${readFileSync(join(here, "../app/vendor/xdelta3/LICENSE"), "utf8").trim()}`);
texts.push("Emscripten runtime (MIT)\n\nhttps://github.com/emscripten-core/emscripten/blob/main/LICENSE");
writeFileSync(join(here, "dist/THIRD_PARTY_LICENSES.txt"), texts.join("\n\n----\n\n") + "\n");
