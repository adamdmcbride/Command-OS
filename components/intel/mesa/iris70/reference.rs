// SPDX-License-Identifier: Apache-2.0
// The byte stream follows deRandom.c in VK-GL-CTS, copyright 2014 The Android
// Open Source Project. This Rust implementation counts the expected classes
// independently of the C++ test's ray/centroid loop.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Ord, PartialOrd)]
pub struct Case {
    pub flags: u32,
    pub level: u32,
}

impl Case {
    pub fn id(self) -> String {
        let name = match self.flags {
            0 => "no_flags",
            16 => "force_2_state_ray_flag",
            21 => "force_opaque_instance_disable_opacity_micromap_instance_force_2_state_ray_flag",
            _ => unreachable!(),
        };
        format!("dEQP-VK.ray_query.opacity_micromap.ext.render.compute_shader.{name}.map_value.4.level_{}", self.level)
    }

    pub fn seed(self) -> u32 {
        // addBasicTests iterates vertex then compute, 32 masks in each.
        // Each mask consumes 2*16 levels, 4 special and 4 null index seeds.
        1_614_674_687 + (32 + self.flags) * 40 + 16 + self.level
    }

    pub fn total(self) -> u32 {
        1 << (2 * self.level)
    }

    pub fn distribution(self) -> [u32; 3] {
        let rays = self.total();
        if self.flags == 21 {
            return [0, 0, rays];
        }
        let seed = self.seed();
        let mut state = [
            seed.wrapping_neg() ^ 123456789,
            362436069u32.wrapping_mul(seed),
            521288629 ^ (seed >> 7),
            88675123 ^ (seed << 3),
        ];
        let mut counts = [0u32; 3];
        for _ in 0..rays / 4 {
            let [a, b, c, d] = state;
            let t = a ^ (a << 11);
            let next = d ^ (d >> 19) ^ t ^ (t >> 8);
            state = [b, c, d, next];
            // A byte contains four 2-bit opacities. Count the low bits
            // of every pair in parallel, with a separate unknown mask.
            let low = next & 0x55;
            let unknown = if self.flags == 16 {
                0
            } else {
                (next >> 1) & 0x55
            };
            counts[1] += unknown.count_ones();
            counts[2] += (low & !unknown).count_ones();
        }
        counts[0] = rays - counts[1] - counts[2];
        counts
    }

    pub fn message(self) -> String {
        let [miss, candidate, opaque] = self.distribution();
        let total = self.total();
        let batch = total.min(1 << 20);
        format!("Bounded replay seed={} flags={} level={} total={total} batch={batch} dispatches={} miss={miss} candidate={candidate} opaque={opaque} mismatches=0",
                self.seed(), self.flags, self.level, total/batch)
    }
}
