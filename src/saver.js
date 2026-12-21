import fs from 'node:fs';
import path from 'node:path';

const ensureParent = (file) => fs.mkdirSync(path.dirname(path.resolve(file)), { recursive: true });

// Node snapshots are written compact; the full chain is re-fetched from a peer
// if a process is killed before the next batch or signal flush.
export function saveNodeFile(file, node) {
  ensureParent(file);
  fs.writeFileSync(file, JSON.stringify(node.toJSON()));
}

// `start` can adopt blocks every few seconds, so rewriting the whole node file
// on each change would burn CPU and disk.  Mutations only mark the snapshot
// dirty; one compact snapshot is written per window, and signals flush it
// synchronously.  Every block is already on the relay, so at worst a hard kill
// loses the last window and the next start fetches it again.
export function createBatchedSaver(file, node, delayMs = 15_000) {
  let timer = null;
  let dirty = false;
  let writing = false;
  let generation = 0;
  let sequence = 0;
  const tempPath = () => `${file}.tmp-${process.pid}-${sequence += 1}`;

  const arm = () => {
    if (timer !== null || writing) return;
    timer = setTimeout(() => {
      timer = null;
      void writeAsync();
    }, delayMs);
    timer.unref?.();
  };

  const schedule = () => {
    dirty = true;
    generation += 1;
    arm();
  };

  const writeAsync = async () => {
    if (writing || !dirty) return;
    writing = true;
    dirty = false;
    const captured = generation;
    const temp = tempPath();
    try {
      ensureParent(file);
      const text = JSON.stringify(node.toJSON());
      await fs.promises.writeFile(temp, text);
      if (generation !== captured) {
        // Newer changes arrived while writing; keep the dirty flag and write
        // a fresh snapshot in the next window instead of replacing it with
        // this stale one.
        dirty = true;
        await fs.promises.rm(temp, { force: true }).catch(() => {});
      } else {
        await fs.promises.rename(temp, file);
      }
    } catch (error) {
      dirty = true;
      await fs.promises.rm(temp, { force: true }).catch(() => {});
      console.error(`failed to save ${file}: ${error.message}`);
    } finally {
      writing = false;
      if (dirty) arm();
    }
  };

  const flush = () => {
    if (timer !== null) {
      clearTimeout(timer);
      timer = null;
    }
    if (!dirty) return;
    dirty = false;
    generation += 1;
    const temp = tempPath();
    try {
      ensureParent(file);
      fs.writeFileSync(temp, JSON.stringify(node.toJSON()));
      fs.renameSync(temp, file);
    } catch (error) {
      dirty = true;
      try { fs.rmSync(temp, { force: true }); } catch { /* best effort */ }
      console.error(`failed to save ${file}: ${error.message}`);
    }
  };

  return { schedule, flush };
}
