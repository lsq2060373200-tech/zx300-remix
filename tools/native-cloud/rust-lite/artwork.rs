// SPDX-License-Identifier: MIT
//! Bound source dimensions before Qt allocates a decoded cover. Inspect only
//! the image header. The caller checks file type, length and end marker on
//! the same open file; this is not a pixel decoder or full-file validator.

const WINDOW: usize = 64 * 1024;
const MAX_FILE: usize = 8 * 1024 * 1024;
const SIDE: u32 = 4096;

trait Header {
    fn at(&mut self, pos: usize, len: usize) -> Option<&[u8]>;
}

impl Header for &[u8] {
    fn at(&mut self, pos: usize, len: usize) -> Option<&[u8]> {
        self.get(pos..pos + len)
    }
}

pub fn inspect(mut prefix: &[u8], file_bytes: usize) -> Option<(u32, u32)> {
    if prefix.len() > WINDOW || prefix.len() > file_bytes { return None; }
    dimensions(&mut prefix, file_bytes)
}

fn dimensions(data: &mut impl Header, bytes: usize) -> Option<(u32, u32)> {
    if bytes > MAX_FILE { return None; }
    let (w, h) = if data.at(0, 2)? == [0xff, 0xd8] {
        jpeg(data, bytes)?
    } else {
        png(data.at(0, 33)?, bytes)?
    };
    // The side limit also bounds w*h <= 1,048,576 without multiplying untrusted values.
    (w != 0 && h != 0 && w <= SIDE && h <= SIDE).then_some((w, h))
}

fn png(h: &[u8], bytes: usize) -> Option<(u32, u32)> {
    // Signature + IHDR, at least one nonempty IDAT, and IEND.
    if bytes < 33 + 13 + 12 || &h[..16] != b"\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR" {
        return None;
    }
    let depth_ok = match h[25] {
        0 => matches!(h[24], 1 | 2 | 4 | 8 | 16),
        2 | 4 | 6 => matches!(h[24], 8 | 16),
        3 => matches!(h[24], 1 | 2 | 4 | 8),
        _ => false,
    };
    if !depth_ok || h[26] != 0 || h[27] != 0 || h[28] > 1 { return None; }
    // Check just the 17 bytes of IHDR type and data, without a CRC table.
    if crc32(&h[12..29]).to_be_bytes() != h[29..33] { return None; }
    Some((u32::from_be_bytes(h[16..20].try_into().ok()?),
          u32::from_be_bytes(h[20..24].try_into().ok()?)))
}

fn crc32(data: &[u8]) -> u32 {
    let mut crc = !0u32;
    for &byte in data {
        crc ^= byte as u32;
        for _ in 0..8 {
            crc = (crc >> 1) ^ (0xedb88320 & 0u32.wrapping_sub(crc & 1));
        }
    }
    !crc
}

fn jpeg(data: &mut impl Header, bytes: usize) -> Option<(u32, u32)> {
    let mut pos = 2;
    loop {
        if data.at(pos, 1)?[0] != 0xff { return None; }
        while data.at(pos, 1)?[0] == 0xff { pos += 1; }
        let marker = data.at(pos, 1)?[0];
        pos += 1;
        // Segment sizes include the two length octets. Both operands are
        // bounded by 64 KiB, so the end offset fits on ARM32.
        let len = u16::from_be_bytes(data.at(pos, 2)?.try_into().ok()?) as usize;
        if len < 2 { return None; }
        pos += len;
        match marker {
            0xe0..=0xef | 0xfe => continue, // APPn or COM
            0xc4 if len >= 19 => continue,  // DHT
            0xdb if len >= 67 => continue,  // DQT
            0xdd if len == 4 => continue,   // DRI
            0xc0 | 0xc2 if len <= 20 => (), // baseline or progressive
            _ => return None,              // including SOS/EOI before SOF
        }
        let segment = data.at(pos - len, len)?;
        let n = *segment.get(7)? as usize;
        // Allow room for at least a single-component SOS, data and EOI.
        if !matches!(n, 1 | 3 | 4) || len != 8 + 3 * n || segment[2] != 8 || pos + 13 > bytes {
            return None;
        }
        let mut blocks = 0;
        for i in (8..len).step_by(3) {
            let (x, y) = (segment[i + 1] >> 4, segment[i + 1] & 15);
            if !(1..=4).contains(&x) || !(1..=4).contains(&y) || segment[i + 2] > 3
                || segment[8..i].iter().step_by(3).any(|&id| id == segment[i]) {
                return None;
            }
            blocks += x * y;
        }
        if blocks > 10 { return None; }
        let height = u16::from_be_bytes([segment[3], segment[4]]);
        let width = u16::from_be_bytes([segment[5], segment[6]]);
        return Some((width as u32, height as u32));
    }
}

// The parser moves forward. Jump directly over large APP/COM segments (for
// example an embedded EXIF preview) instead of ever buffering a 64 KiB prefix.
struct Window<F> {
    read: F,
    buf: [u8; 512],
    start: usize,
    end: usize,
    limit: usize,
}

impl<F: FnMut(usize, &mut [u8]) -> bool> Header for Window<F> {
    fn at(&mut self, pos: usize, len: usize) -> Option<&[u8]> {
        if pos < self.start || pos + len > self.limit || len > self.buf.len() { return None; }
        if pos + len > self.end {
            let keep = self.end.saturating_sub(pos);
            if keep > 0 { self.buf.copy_within(pos - self.start..pos - self.start + keep, 0); }
            self.start = pos;
            self.end = (pos + self.buf.len()).min(self.limit);
            if !(self.read)(pos + keep, &mut self.buf[keep..self.end - pos]) { return None; }
        }
        self.buf.get(pos - self.start..pos - self.start + len)
    }
}

fn read_size(bytes: usize, read: impl FnMut(usize, &mut [u8]) -> bool) -> u32 {
    let mut window = Window {
        read, buf: [0; 512], start: 0, end: 0, limit: bytes.min(WINDOW),
    };
    dimensions(&mut window, bytes).map_or(0, |(w, h)| (w << 16) | h)
}

/// The caller retains the open file. Short reads or EOF during inspection
/// fail closed; never read past the original stat size or reopen by path.
#[cfg(unix)]
#[no_mangle]
pub extern "C" fn zx_artwork_fd_size(fd: i32, file_bytes: usize) -> u32 {
    extern "C" {
        // Use the explicit 64-bit offset symbol on 32-bit glibc as well.
        #[cfg_attr(all(target_os = "linux", target_env = "gnu"), link_name = "pread64")]
        fn pread(fd: i32, buf: *mut u8, len: usize, offset: i64) -> isize;
    }
    read_size(file_bytes, |pos, buf| {
        // SAFETY: buf covers exactly the requested writable bytes, offset < 64 KiB.
        unsafe { pread(fd, buf.as_mut_ptr(), buf.len(), pos as i64) == buf.len() as isize }
    })
}

// Windows host tests open a private binary CRT descriptor. Restore its
// cursor even when validation failed; the target uses pread exclusively.
#[cfg(windows)]
#[no_mangle]
pub extern "C" fn zx_artwork_fd_size(fd: i32, file_bytes: usize) -> u32 {
    extern "C" {
        fn _lseeki64(fd: i32, offset: i64, whence: i32) -> i64;
        fn _read(fd: i32, buf: *mut u8, len: u32) -> i32;
    }
    if fd < 0 { return 0; }
    // SAFETY: the CRT receives the private descriptor and bounded 512-byte buffer.
    unsafe {
        let saved = _lseeki64(fd, 0, 1);
        if saved < 0 { return 0; }
        let size = read_size(file_bytes, |pos, buf| {
            _lseeki64(fd, pos as i64, 0) == pos as i64
                && _read(fd, buf.as_mut_ptr(), buf.len() as u32) == buf.len() as i32
        });
        if _lseeki64(fd, saved, 0) == saved { size } else { 0 }
    }
}

/// Returns width in the upper 16 bits and height in the lower 16, or zero.
///
/// # Safety
/// Non-null data must point to len readable, stable bytes for this call.
#[no_mangle]
pub unsafe extern "C" fn zx_artwork_size(data: *const u8, len: usize, file_bytes: usize) -> u32 {
    if data.is_null() || len == 0 || len > WINDOW || len > file_bytes || file_bytes > MAX_FILE {
        return 0;
    }
    let header = unsafe { core::slice::from_raw_parts(data, len) };
    inspect(header, file_bytes).map_or(0, |(w, h)| (w << 16) | h)
}

#[cfg(test)]
mod tests {
    use super::*;
    const PNG: &[u8; 33] = b"\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\0\x02\0\0\0\x02\x08\x02\0\0\0\xfd\xd4\x9a\x73";
    const JPEG: &[u8; 27] = &[
        255,216, 255,225,0,4,255,192, 255,192,0,17,8,0,240,1,64,
        3, 1,0x22,0, 2,0x11,1, 3,0x11,1,
    ];

    #[test]
    fn png_ihdr_and_budget() {
        assert_eq!(inspect(PNG, 73), Some((2, 2)));
        for i in 0..PNG.len() { assert_eq!(inspect(&PNG[..i], 73), None); }
        for i in 0..PNG.len() {
            let mut h = *PNG;
            h[i] ^= 1;
            assert_eq!(inspect(&h, 73), None);
        }
        for (w, h) in [(0u32, 1u32), (1, 0), (1025, 1), (2, u32::MAX), (1024, 1024)] {
            let mut p = *PNG;
            p[16..20].copy_from_slice(&w.to_be_bytes());
            p[20..24].copy_from_slice(&h.to_be_bytes());
            let crc = crc32(&p[12..29]);
            p[29..].copy_from_slice(&crc.to_be_bytes());
            assert_eq!(inspect(&p, MAX_FILE), (w == 1024).then_some((w, h)));
        }
        assert_eq!(inspect(PNG, 45), None);
        assert_eq!(inspect(PNG, MAX_FILE + 1), None);
    }

    #[test]
    fn jpeg_segments_and_components() {
        assert_eq!(inspect(JPEG, 3000), Some((320, 240)));
        let mut progressive = *JPEG;
        progressive[9] = 0xc2;
        assert_eq!(inspect(&progressive, 3000), Some((320, 240)));
        for i in 0..JPEG.len() { assert_eq!(inspect(&JPEG[..i], 3000), None); }
        for (i, value) in [(2,0), (4,255), (5,0), (5,1), (9,0xda), (9,0xd9), (9,0xc3),
                           (11,16), (12,12), (14,0), (15,4), (17,1), (19,0), (21,1), (23,4)] {
            let mut h = *JPEG;
            h[i] = value;
            assert_eq!(inspect(&h, 3000), None);
        }
        assert_eq!(inspect(JPEG, JPEG.len() + 2), None);
        assert_eq!(inspect(&[255, 216, 255, 255], 99), None);
    }

    #[test]
    fn bounded_metadata_and_c_abi() {
        let mut h = [0; WINDOW + 1];
        h[..4].copy_from_slice(&JPEG[..4]);
        let sof = WINDOW - 19;
        h[4..6].copy_from_slice(&((sof - 4) as u16).to_be_bytes());
        h[sof..WINDOW].copy_from_slice(&JPEG[8..]);
        for size in [512, 4096, WINDOW - 1, WINDOW + 1] {
            assert_eq!(inspect(&h[..size], MAX_FILE), None);
        }
        assert_eq!(inspect(&h[..WINDOW], 123), None);
        unsafe {
            assert_eq!(zx_artwork_size(h.as_ptr(), WINDOW, MAX_FILE), (320 << 16) | 240);
            assert_eq!(zx_artwork_size(h.as_ptr(), WINDOW + 1, MAX_FILE), 0);
            assert_eq!(zx_artwork_size(core::ptr::null(), 1, 1), 0);
        }
    }

    #[test]
    fn window_skips_previews_and_handles_every_sof_split() {
        let mut h = [0; WINDOW];
        h[..4].copy_from_slice(&JPEG[..4]);
        for sof in (490..=514).chain([WINDOW - 19]) {
            h[4..6].copy_from_slice(&((sof - 4) as u16).to_be_bytes());
            h[sof..sof + 19].copy_from_slice(&JPEG[8..]);
            let (mut end, mut count) = (0, 0);
            let size = read_size(MAX_FILE, |pos, buf| {
                assert!(pos >= end && buf.len() <= 512);
                end = pos + buf.len();
                buf.copy_from_slice(&h[pos..end]);
                count += 1;
                true
            });
            assert_eq!(size, (320 << 16) | 240);
            assert_eq!(count, if sof + 19 <= 512 { 1 } else { 2 });
        }
        // Never process partial bytes after a failed read.
        assert_eq!(read_size(MAX_FILE, |pos, buf| {
            buf.copy_from_slice(&h[pos..pos + buf.len()]);
            pos == 0
        }), 0);
    }

    #[test]
    fn png_needs_only_one_read_and_oversize_files_need_none() {
        for bytes in [73, MAX_FILE] {
            let mut reads = 0;
            assert_eq!(read_size(bytes, |pos, buf| {
                assert_eq!((pos, buf.len()), (0, bytes.min(512)));
                buf[..PNG.len()].copy_from_slice(PNG);
                reads += 1;
                true
            }), 2 << 16 | 2);
            assert_eq!(reads, 1);
        }
        for bytes in [0, 1, MAX_FILE + 1, usize::MAX] {
            assert_eq!(read_size(bytes, |_, _| panic!("unexpected read")), 0);
        }
    }
}
