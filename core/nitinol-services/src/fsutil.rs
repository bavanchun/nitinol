//! File reading shared by the services that parse files other programs write.

use std::fs::{self, OpenOptions};
use std::io::{self, Read};
use std::os::unix::fs::{MetadataExt, OpenOptionsExt};
use std::path::Path;

/// Reads a regular file of at most `max_bytes`. `NotFound` is returned as-is so
/// callers can treat a missing file differently from an unreadable one.
///
/// The open is non-blocking and never takes a controlling terminal, so a FIFO
/// or device put at the path cannot hang the caller; it is refused instead.
pub(crate) fn read_regular(path: &Path, max_bytes: u64) -> io::Result<(Vec<u8>, fs::Metadata)> {
    let mut file = OpenOptions::new()
        .read(true)
        .custom_flags(libc::O_NONBLOCK | libc::O_NOCTTY)
        .open(path)?;
    let meta = file.metadata()?;
    if !meta.is_file() {
        return Err(io::Error::new(io::ErrorKind::InvalidData, "path is not a regular file"));
    }
    let mut bytes = Vec::with_capacity(usize::try_from(meta.size().min(max_bytes)).unwrap_or(0));
    let read = (&mut file).take(max_bytes + 1).read_to_end(&mut bytes)?;
    if read as u64 > max_bytes {
        return Err(io::Error::new(io::ErrorKind::InvalidData, "file is too large"));
    }
    Ok((bytes, meta))
}
