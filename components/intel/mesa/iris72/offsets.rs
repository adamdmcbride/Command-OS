//! CPU address model only. No Vulkan resources are bound or submitted.
//! Validate a possible lowering before any change to HasVK's buffer ABI.
use std::hint::black_box;

#[derive(Debug, PartialEq)]
struct Address {
    region: u32,
    byte: u32,
}

// Keep the region selector before multiplication could discard any high bits.
// An element must be contained in one region. Both sizes are powers of two.
fn locate<const STRIDE_LOG: u32, const REGION_LOG: u32>(index: u32) -> Address {
    const {
        assert!(STRIDE_LOG < REGION_LOG && REGION_LOG < 32);
    }
    let low_bits = REGION_LOG - STRIDE_LOG;
    Address {
        region: index >> low_bits,
        byte: (index & ((1 << low_bits) - 1)) << STRIDE_LOG,
    }
}

fn check<const STRIDE_LOG: u32, const REGION_LOG: u32>(index: u32) -> u64 {
    let a = black_box(locate::<STRIDE_LOG, REGION_LOG>(index));
    let full = u64::from(index) << STRIDE_LOG;
    let reconstructed = (u64::from(a.region) << REGION_LOG) + u64::from(a.byte);
    assert_eq!(reconstructed, full);
    assert!(a.byte + (1 << STRIDE_LOG) <= (1 << REGION_LOG));
    // The single-surface Haswell instruction uses a 32-bit shift.
    u64::from(u64::from(index << STRIDE_LOG) != full)
}

fn main() {
    let rays = 1u32 << 30;
    let (mut reads, mut writes) = (0, 0);
    // Check in shader invocation order. Expose both address components so
    // the optimizer cannot replace the audit with a closed-form count.
    for lane in 0..1024 {
        for index in (lane..rays).step_by(1024) {
            let i = black_box(index);
            reads += check::<4, 30>(i);
            writes += check::<2, 30>(i);
        }
    }
    assert_eq!((reads, writes), (805_306_368, 0));
    let inputs = locate::<4, 30>(rays - 1).region + 1;
    let outputs = locate::<2, 30>(rays - 1).region + 1;
    println!("CPU model rays={rays} input_regions={inputs} output_regions={outputs}");
    println!("single_surface_wrapped_reads={reads} single_surface_wrapped_writes={writes} split_mismatches=0");
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn one_gib_boundary_and_first_alias() {
        assert_eq!(
            locate::<4, 30>((1 << 26) - 1),
            Address {
                region: 0,
                byte: (1 << 30) - 16
            }
        );
        assert_eq!(locate::<4, 30>(1 << 26), Address { region: 1, byte: 0 });
        assert_eq!(locate::<4, 30>(1 << 28), Address { region: 4, byte: 0 });
        assert_eq!(
            locate::<2, 30>((1 << 30) - 1),
            Address {
                region: 3,
                byte: (1 << 30) - 4
            }
        );
    }
}
