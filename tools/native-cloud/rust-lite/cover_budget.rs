// SPDX-License-Identifier: MIT
//! Separate from audio pressure: allow playback even when no new images fit.
//! Only the UI service owns the previous level and schedules a collection.
const MIB: i32 = 1024;

#[repr(C)]
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub struct Budget {
    pub level: u32,
    pub radius: u32,
    pub row_px: u32,
    pub player_px: u32,
    pub spacing_ms: u32,
}

// On ZX300 the QML host and its decoded artwork share the Sony process.
// Keep margin before the observed ~222 MiB RSS crash. RSS alone cannot tell
// us how much is reclaimable, so use it to reduce the budget, not lock out
// covers indefinitely on a device with ample free RAM.
#[no_mangle]
pub extern "C" fn zx_cover_budget(available_kib: i32, rss_kib: u32, previous: u32) -> Budget {
    let rss = rss_kib / 1024;
    let stop = if previous == 2 { 38 } else { 26 };
    let reduce = if previous == 0 { 42 } else { 54 };
    if available_kib < stop * MIB ||
        (rss >= 206 && available_kib < if previous == 2 { 54 * MIB } else { 44 * MIB }) {
        return Budget { level: 2, radius: 0, row_px: 0, player_px: 0, spacing_ms: 180 };
    }
    if available_kib < reduce * MIB || rss >= if previous == 0 { 178 } else { 164 } {
        return Budget { level: 1, radius: 1, row_px: 80, player_px: 240, spacing_ms: 120 };
    }
    Budget { level: 0, radius: 3, row_px: 96, player_px: 240, spacing_ms: 68 }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn logged_crash_sample_drops_all_textures() {
        let avail = 18276 + (3372 - 216 - 304) * 3 / 4;
        let b = zx_cover_budget(avail, 226828, 0);
        assert_eq!((b.level, b.row_px, b.player_px), (2, 0, 0));
        assert_eq!(zx_cover_budget(-1, 0, 0).level, 2);
        assert_eq!(zx_cover_budget(39 * MIB, 211 * 1024, 1).level, 2);
        assert_eq!(zx_cover_budget(66 * MIB, 211 * 1024, 2).level, 1);
    }

    #[test]
    fn recovery_hysteresis_and_bounded_decode() {
        let mut previous = 0;
        for (avail, expected) in [(64,0),(41,1),(43,1),(25,2),(27,2),(37,2),(39,1),(50,1),(56,0)] {
            let b = zx_cover_budget(avail * MIB, 0, previous);
            assert_eq!(b.level, expected);
            previous = b.level;
            assert!(b.radius <= 3 && b.spacing_ms >= 68);
            assert!(7 * b.row_px * b.row_px * 4 <= 448 * 1024);
            assert!(b.player_px <= 240);
        }
        assert_eq!(zx_cover_budget(80 * MIB, 185 * 1024, 0).level, 1);
        assert_eq!(zx_cover_budget(80 * MIB, 170 * 1024, 1).level, 1);
        assert_eq!(zx_cover_budget(80 * MIB, 160 * 1024, 1).level, 0);
    }
}
