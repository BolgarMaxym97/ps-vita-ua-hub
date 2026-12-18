// The emscripten module built by web/xdelta/build.sh.
export interface XdModule {
  HEAPU8: Uint8Array;
  HEAPF64: Float64Array;
  _xd_encode(srcSize: number, tgtSize: number): number;
  _xd_decode(srcSize: number, delta: number, deltaLen: number, shaOut: number, sizeOut: number): number;
  _xd_sha256(which: number, size: number, shaOut: number): number;
  _xd_error(): number;
  _malloc(size: number): number;
  _free(ptr: number): void;
  UTF8ToString(ptr: number): string;
}

export default function createXdModule(init: {
  xdRead(which: number, offset: number, buf: number, len: number): number;
  xdWrite(buf: number, len: number): number;
  xdProgress(done: number): void;
}): Promise<XdModule>;
