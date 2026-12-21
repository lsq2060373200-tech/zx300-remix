//! R25.7: allocation-free PCM transport. No Rust standard library or allocator.
//! C owns worker IPC/ALSA and serializes the tagged wet ring using its mutex.
#![no_std]
use core::ptr::{addr_of, addr_of_mut, copy_nonoverlapping, read, write};
use core::sync::atomic::{AtomicU32, Ordering::{Acquire, Release, Relaxed}};
const N: usize = 512;
const IN_Q: usize = 320;
const WET_Q: usize = 128;
const IN_SAMPLES: usize = N*2;
const WET_SAMPLES: usize = N*8;
const DRY_FRAMES: usize = 320*N;
static HEAD: AtomicU32 = AtomicU32::new(0);
static TAIL: AtomicU32 = AtomicU32::new(0);
static mut INPUT: [[f32; IN_SAMPLES]; IN_Q] = [[0.; IN_SAMPLES]; IN_Q];
static mut WET: [[f32; WET_SAMPLES]; WET_Q] = [[0.; WET_SAMPLES]; WET_Q];
static mut TAGS: [u64; WET_Q] = [0; WET_Q];
extern "C" { fn abort() -> !; }
#[panic_handler]
fn panic(_: &core::panic::PanicInfo<'_>) -> ! { unsafe { abort() } }
#[no_mangle] pub extern "C" fn rust_eh_personality() {}
// Only call while no producer/consumer exists. Old PCM is unreachable after reset.
#[no_mangle] pub unsafe extern "C" fn r257_reset() {
    HEAD.store(0, Relaxed); TAIL.store(0, Relaxed);
    for i in 0..WET_Q { write(addr_of_mut!(TAGS).cast::<u64>().add(i), 0); }
}
#[no_mangle] pub extern "C" fn r257_pending() -> u32 {
    HEAD.load(Acquire).wrapping_sub(TAIL.load(Acquire))
}
#[no_mangle] pub extern "C" fn r257_ring_bytes() -> usize {
    IN_Q*IN_SAMPLES*4 + WET_Q*WET_SAMPLES*4 + WET_Q*8
}
// Single producer (decoder) and single consumer (AI IPC thread).
#[no_mangle] pub unsafe extern "C" fn r257_push(src: *const f32) -> i32 {
    let h=HEAD.load(Relaxed); let t=TAIL.load(Acquire);
    if src.is_null() || h.wrapping_sub(t)>=IN_Q as u32 { return 0; }
    let dst=addr_of_mut!(INPUT).cast::<f32>().add((h as usize%IN_Q)*IN_SAMPLES);
    copy_nonoverlapping(src,dst,IN_SAMPLES);
    HEAD.store(h.wrapping_add(1),Release); 1
}
#[no_mangle] pub unsafe extern "C" fn r257_pop(dst: *mut f32) -> i32 {
    let t=TAIL.load(Relaxed);
    if dst.is_null() || t==HEAD.load(Acquire) { return 0; }
    let src=addr_of!(INPUT).cast::<f32>().add((t as usize%IN_Q)*IN_SAMPLES);
    copy_nonoverlapping(src,dst,IN_SAMPLES);
    TAIL.store(t.wrapping_add(1),Release); 1
}
// Both calls require the same external mutex. A tag of zero is invalid.
#[no_mangle] pub unsafe extern "C" fn r257_wet_put(tag:u64,src:*const f32) {
    if tag==0 || src.is_null() { return; }
    let i=((tag-1)%WET_Q as u64) as usize;
    copy_nonoverlapping(src,addr_of_mut!(WET).cast::<f32>().add(i*WET_SAMPLES),WET_SAMPLES);
    write(addr_of_mut!(TAGS).cast::<u64>().add(i),tag);
}
#[no_mangle] pub unsafe extern "C" fn r257_wet_get(tag:u64,dst:*mut f32)->i32 {
    if tag==0 || dst.is_null() { return 0; }
    let i=((tag-1)%WET_Q as u64) as usize;
    if read(addr_of!(TAGS).cast::<u64>().add(i))!=tag { return 0; }
    copy_nonoverlapping(addr_of!(WET).cast::<f32>().add(i*WET_SAMPLES),dst,WET_SAMPLES); 1
}
// Render exactly 4*n stereo frames. Wet is the unfiltered, delay-aligned AI block.
// Dry-only fallback uses linear interpolation and the original source timeline.
// No allocation, mutex, file I/O, or waiting. Caller owns all passed buffers.
#[no_mangle] pub unsafe extern "C" fn r257_render(dry:*const i32, wet:*const f32,
    dst:*mut i32, emitted:u64, accepted:u64, n:u32, have:i32,
    mix:*mut f32, delta:*mut f32, pad:f32)->i32 {
    if dry.is_null() || dst.is_null() || mix.is_null() || delta.is_null() ||
       (have!=0 && wet.is_null()) || n==0 || n as usize>N ||
       emitted%N as u64+n as u64>N as u64 || accepted<emitted ||
       n as u64>accepted-emitted || accepted-emitted>DRY_FRAMES as u64 { return 0; }
    let off=(emitted%N as u64) as usize;
    let mut m=read(mix);
    for i in 0..(n as usize*4) {
        let k=emitted+(i/4) as u64; let phase=(i%4) as i64;
        // Fade over 512 high-rate frames (same time as R25.6's 256 at 2x).
        m=if have!=0 { (m+1.0/512.0).min(1.) } else { (m-1.0/512.0).max(0.) };
        for c in 0..2 {
            let a=read(dry.add(((k%DRY_FRAMES as u64) as usize)*2+c));
            let mut d=a;
            if phase!=0 && k+1<accepted {
                let b=read(dry.add((((k+1)%DRY_FRAMES as u64) as usize)*2+c));
                d=((a as i64*(4-phase)+b as i64*phase)/4) as i32;
            }
            let mut v=if pad==1.0 { d } else {
                let y=(d as f64)*(pad as f64);
                if y>=2147483647.0 { i32::MAX } else if y<= -2147483648.0 { i32::MIN } else { y as i32 }
            };
            if have!=0 || m>0. {
                let base=(d as f64/2147483648.0) as f32;
                if have!=0 { write(delta.add(c),read(wet.add((off*4+i)*2+c))-base); }
                let x=(base+read(delta.add(c))*m)*pad;
                v=if x>=1. {i32::MAX} else if x<= -1. {i32::MIN} else {(x as f64*2147483648.0) as i32};
            }
            write(dst.add(i*2+c),v);
        }
    }
    write(mix,m); 1
}
