//! File access for `config.json`: bounded reads that report the file identity,
//! and atomic replacement (temp file, fsync, rename, directory fsync).

use std::fs::{self, File, OpenOptions};
use std::io::{self, Read, Write};
use std::os::unix::fs::{DirBuilderExt, MetadataExt, OpenOptionsExt};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};

/// A config file larger than this is not an end-4 config; refuse to load it.
const MAX_CONFIG_BYTES: u64 = 16 * 1024 * 1024;

/// Identity of one version of the file. A rename-based writer changes the
/// inode; an in-place writer changes the size or the modification time.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) struct FileId {
    dev: u64,
    ino: u64,
    size: u64,
    mtime_sec: i64,
    mtime_nsec: i64,
}

impl FileId {
    fn of(meta: &fs::Metadata) -> Self {
        FileId {
            dev: meta.dev(),
            ino: meta.ino(),
            size: meta.size(),
            mtime_sec: meta.mtime(),
            mtime_nsec: meta.mtime_nsec(),
        }
    }
}

pub(super) struct Contents {
    pub bytes: Vec<u8>,
    pub id: FileId,
    pub mode: u32,
}

/// Reads the whole file. `NotFound` is returned as-is so callers can treat a
/// missing file differently from an unreadable one.
pub(super) fn read(path: &Path) -> io::Result<Contents> {
    let mut file = OpenOptions::new()
        .read(true)
        .custom_flags(libc::O_NONBLOCK | libc::O_NOCTTY)
        .open(path)?;
    let meta = file.metadata()?;
    if !meta.is_file() {
        return Err(io::Error::new(
            io::ErrorKind::InvalidData,
            "config path is not a regular file",
        ));
    }
    let mut bytes = Vec::with_capacity(usize::try_from(meta.size().min(MAX_CONFIG_BYTES)).unwrap_or(0));
    let read = (&mut file).take(MAX_CONFIG_BYTES + 1).read_to_end(&mut bytes)?;
    if read as u64 > MAX_CONFIG_BYTES {
        return Err(io::Error::new(io::ErrorKind::InvalidData, "config file is too large"));
    }
    Ok(Contents {
        bytes,
        id: FileId::of(&meta),
        mode: meta.mode() & 0o7777,
    })
}

/// Identity of the file at `path` right now (`None` when it does not exist).
pub(super) fn current_id(path: &Path) -> io::Result<Option<FileId>> {
    match fs::metadata(path) {
        Ok(meta) => Ok(Some(FileId::of(&meta))),
        Err(err) if err.kind() == io::ErrorKind::NotFound => Ok(None),
        Err(err) => Err(err),
    }
}

/// Resolves a symlinked config (dotfile managers do this) so the rename
/// replaces the target and the link stays a link.
pub(super) fn write_target(path: &Path) -> PathBuf {
    fs::canonicalize(path).unwrap_or_else(|_| {
        fs::read_link(path).map_or_else(
            |_| path.to_path_buf(),
            |target| {
                if target.is_absolute() {
                    target
                } else {
                    path.parent().unwrap_or(Path::new(".")).join(target)
                }
            },
        )
    })
}

static TEMP_COUNTER: AtomicU64 = AtomicU64::new(0);

/// Replaces `target` with `bytes` atomically: readers see the old or the new
/// content, never a partial file. A new file is created `0600`; an existing
/// one keeps its permission bits.
pub(super) fn prepare_write(target: &Path, bytes: &[u8], mode: Option<u32>) -> io::Result<PreparedWrite> {
    let dir = target
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    fs::DirBuilder::new().recursive(true).mode(0o700).create(dir)?;
    let name = target
        .file_name()
        .ok_or_else(|| io::Error::new(io::ErrorKind::InvalidInput, "config path has no file name"))?
        .to_string_lossy();
    let temp = dir.join(format!(
        ".{name}.nitinol-{}-{}.tmp",
        std::process::id(),
        TEMP_COUNTER.fetch_add(1, Ordering::Relaxed)
    ));

    let mut file = OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(mode.unwrap_or(0o600))
        .open(&temp)?;
    let prepared = PreparedWrite {
        temp,
        target: target.to_path_buf(),
        dir: dir.to_path_buf(),
    };
    file.write_all(bytes)?;
    file.sync_all()?;
    Ok(prepared)
}

pub(super) struct PreparedWrite {
    temp: PathBuf,
    target: PathBuf,
    dir: PathBuf,
}

impl PreparedWrite {
    pub fn commit(self) -> io::Result<()> {
        fs::rename(&self.temp, &self.target)?;
        if let Err(err) = File::open(&self.dir).and_then(|dir| dir.sync_all()) {
            crate::report(format_args!("config directory sync failed after rename: {err}"));
        }
        Ok(())
    }
}

impl Drop for PreparedWrite {
    fn drop(&mut self) {
        let _ = fs::remove_file(&self.temp);
    }
}

#[cfg(test)]
pub(super) fn atomic_write(target: &Path, bytes: &[u8], mode: Option<u32>) -> io::Result<()> {
    prepare_write(target, bytes, mode)?.commit()
}
