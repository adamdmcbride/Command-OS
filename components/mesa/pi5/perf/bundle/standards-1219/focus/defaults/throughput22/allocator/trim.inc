/* Index consecutive blocks of temp IDs by their earliest start. No
 * ordering assumption is valid for inserted loads or payload values.
 * Return false to use the ordinary loop when all ranges overlap.
 */
static bool
add_block_interferences(struct v3d_compile *c)
{
        const uint32_t n = c->num_temps;
        int32_t earliest[256];
        uint32_t shift = 4;
        while ((n >> shift) >= 256)
                shift++;

        int32_t first_end = INT32_MAX;
        int32_t last_start = INT32_MIN;
        for (uint32_t k = 0; k < n; k++) {
                uint32_t group = k >> shift;
                if ((k & ((1u << shift) - 1)) == 0 ||
                    c->temp_start[k] < earliest[group])
                        earliest[group] = c->temp_start[k];
                if (c->temp_start[k] > last_start)
                        last_start = c->temp_start[k];
                if (c->temp_end[k] < first_end)
                        first_end = c->temp_end[k];
        }
        if (first_end > last_start)
                return false;

        int32_t highest_min = earliest[0];
        for (uint32_t k = 1; k <= ((n - 1) >> shift); k++) {
                if (earliest[k] > highest_min)
                        highest_min = earliest[k];
        }

        for (uint32_t i = 0; i < n; i++) {
                if (c->temp_start[i] > c->temp_end[i])
                        c->nodes.info[temp_to_node(c, i)].unused = true;

                const int32x4_t start = vdupq_n_s32(c->temp_start[i]);
                const int32x4_t end = vdupq_n_s32(c->temp_end[i]);
                const uint8x8_t bits = { 1, 2, 4, 8, 16, 32, 64, 128 };

                for (uint32_t j = i + 1; j < n; ) {
                        uint32_t limit = n;
                        /* Skip only blocks that entirely fail interferes().
                         * When none can be skipped, scan to n in one run.
                         */
                        if (c->temp_end[i] <= highest_min) {
                                uint32_t group = j >> shift;
                                if (group < ((n - 1) >> shift))
                                        limit = (group + 1) << shift;
                                if (earliest[group] >= c->temp_end[i]) {
                                        j = limit;
                                        continue;
                                }
                        }

                        /* Evaluate both strict signed comparisons per lane.
                         * Emit the same edges in the same order as scalar.
                         */
                        while (limit - j >= 8) {
                                const int32_t *s = c->temp_start + j;
                                const int32_t *e = c->temp_end + j;
                                uint32x4_t lo = vandq_u32(vcltq_s32(start, vld1q_s32(e)),
                                                        vcltq_s32(vld1q_s32(s), end));
                                uint32x4_t hi = vandq_u32(vcltq_s32(start, vld1q_s32(e + 4)),
                                                        vcltq_s32(vld1q_s32(s + 4), end));
                                uint16x8_t both = vcombine_u16(vmovn_u32(lo), vmovn_u32(hi));
                                unsigned mask = vaddv_u8(vand_u8(vmovn_u16(both), bits));
                                if (mask == 255)
                                        break;
                                while (mask) {
                                        uint32_t k = j + __builtin_ctz(mask);
                                        ra_add_node_interference(c->g,
                                                                 temp_to_node(c, i),
                                                                 temp_to_node(c, k));
                                        mask &= mask - 1;
                                }
                                j += 8;
                        }
                        for (; j < limit; j++) {
                                if (interferes(c->temp_start[i], c->temp_end[i],
                                               c->temp_start[j], c->temp_end[j])) {
                                        ra_add_node_interference(c->g,
                                                                 temp_to_node(c, i),
                                                                 temp_to_node(c, j));
                                }
                        }
                }
        }
        return true;
}
