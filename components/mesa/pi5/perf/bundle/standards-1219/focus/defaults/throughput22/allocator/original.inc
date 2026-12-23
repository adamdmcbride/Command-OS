        /* Add register interferences based on liveness data */
        for (uint32_t i = 0; i < c->num_temps; i++) {
                /* And while we are here, let's also flag nodes for
                 * unused temps.
                 */
                if (c->temp_start[i] > c->temp_end[i])
                        c->nodes.info[temp_to_node(c, i)].unused = true;

                for (uint32_t j = i + 1; j < c->num_temps; j++) {
                        if (interferes(c->temp_start[i], c->temp_end[i],
                                       c->temp_start[j], c->temp_end[j])) {
                                ra_add_node_interference(c->g,
                                                         temp_to_node(c, i),
                                                         temp_to_node(c, j));
                        }
                }
        }
