   {
      /* Read count before firstInstance. The table is always readable,
       * so even an inactive record cannot cause a speculative input read.
       * Reinitialize every patch on replay including now-inactive records.
       */
      nir_def *counted = nir_ine_imm(&b, off_addr, 0);
      nir_def *count_va = push_word(&b, offsetof(struct v3dv_xfb_op, cnt[1]));
      nir_def *n = load_word(&b, nir_bcsel(&b, counted, count_va, sub_addr));
      nir_def *index = push_word(&b, offsetof(struct v3dv_xfb_op, base[0]));
      nir_def *live = nir_ior(&b, nir_ieq_imm(&b, off_addr, 0),
                              nir_ult(&b, index, n));
      nir_def *first_va = push_word(&b, offsetof(struct v3dv_xfb_op, cnt[0]));
      nir_def *first = load_word(&b, nir_bcsel(&b, live, first_va, sub_addr));
      nir_variable *j = nir_local_variable_create(b.impl, glsl_uint_type(), "zero_i");
      nir_store_var(&b, j, nir_imm_int(&b, 0), 1);
      nir_push_loop(&b);
      {
         nir_def *i = nir_load_var(&b, j);
         nir_break_if(&b, nir_uge(&b, i, mask));
         nir_def *e = nir_iadd(&b, sub_addr, nir_ishl_imm(&b, i, 4));
         nir_def *dst = load_word(&b, e);
         nir_def *base = load_word(&b, nir_iadd_imm(&b, e, 4));
         nir_def *step = load_word(&b, nir_iadd_imm(&b, e, 8));
         nir_def *valid = load_word(&b, nir_iadd_imm(&b, e, 12));
         nir_def *ok = nir_iand(&b, live, nir_ult(&b, first, valid));
         nir_def *addr = nir_iadd(&b, base, nir_imul(&b, first, step));
         store_word(&b, dst, nir_bcsel(&b, ok, addr, rec_addr));
         nir_store_var(&b, j, nir_iadd_imm(&b, i, 1), 1);
      }
      nir_pop_loop(&b, NULL);
   }
