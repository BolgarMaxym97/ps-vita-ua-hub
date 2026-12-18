// A structured clone keeps Blobs in browser storage, without base64 or server uploads.
let connection: Promise<IDBDatabase> | undefined;

export async function draftStore<T>(key: string, value?: T | null): Promise<T | undefined> {
  const db = await (connection ??= new Promise<IDBDatabase>((resolve, reject) => {
    const open = indexedDB.open("ua-hub-translation-drafts", 1);
    open.onupgradeneeded = () => open.result.createObjectStore("drafts");
    open.onsuccess = () => resolve(open.result);
    open.onerror = () => reject(open.error);
  }));
  return new Promise((resolve, reject) => {
    const transaction = db.transaction("drafts", value === undefined ? "readonly" : "readwrite");
    const store = transaction.objectStore("drafts");
    const read = value === undefined ? store.get(key) : null;
    if (value === null) store.delete(key);
    else if (value !== undefined) store.put(value, key);
    transaction.oncomplete = () => resolve(read?.result);
    transaction.onabort = () => reject(transaction.error);
  });
}
