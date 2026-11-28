#include <tessera/tessera.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static tessera_header_v1 make_header(size_t size) {
  tessera_header_v1 h = {(uint32_t)size, 1, 0};
  return h;
}

static int fail_ctx(const char *msg, const tessera_context_v1 *ctx) {
  fprintf(stderr, "%s (code=%d phase=%u)\n", msg, (int)ctx->code,
          (unsigned)ctx->phase);
  return 1;
}

static uint8_t *read_rom(const char *path, size_t *out_size) {
  FILE *f = fopen(path, "rb");
  if (!f)
    return NULL;
  if (fseek(f, 0, SEEK_END) != 0) {
    fclose(f);
    return NULL;
  }
  long len = ftell(f);
  if (len <= 0 || len > 64L * 1024L * 1024L || fseek(f, 0, SEEK_SET) != 0) {
    fclose(f);
    return NULL;
  }
  uint8_t *buf = (uint8_t *)malloc((size_t)len);
  if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len) {
    free(buf);
    fclose(f);
    return NULL;
  }
  fclose(f);
  *out_size = (size_t)len;
  return buf;
}

static int write_ppm(const char *path, const tessera_original_frame_v1 *frame) {
  FILE *f = fopen(path, "wb");
  if (!f)
    return 0;
  if (fprintf(f, "P6\n%u %u\n255\n", (unsigned)frame->width,
              (unsigned)frame->height) < 0) {
    fclose(f);
    return 0;
  }
  for (uint32_t y = 0; y < frame->height; ++y) {
    const uint8_t *row = frame->pixels.data + (size_t)y * frame->row_bytes;
    for (uint32_t x = 0; x < frame->width; ++x) {
      if (fwrite(row + (size_t)x * 4, 1, 3, f) != 3) {
        fclose(f);
        return 0;
      }
    }
  }
  return fclose(f) == 0;
}

static int has_backend(const char *id, tessera_context_v1 *ctx) {
  uint32_t req = 0;
  if (tessera_backends_enumerate_v1(NULL, 0, &req, ctx) !=
          TESSERA_BUFFER_TOO_SMALL ||
      req == 0 || req > 16)
    return 0;
  tessera_backend_info_v1 list[16];
  for (uint32_t i = 0; i < req; ++i) {
    memset(&list[i], 0, sizeof(list[i]));
    list[i].header = make_header(sizeof(list[i]));
  }
  if (tessera_backends_enumerate_v1(list, req, &req, ctx) != TESSERA_OK)
    return 0;
  for (uint32_t i = 0; i < req; ++i)
    if (strcmp(list[i].id, id) == 0)
      return 1;
  return 0;
}

int main(int argc, char **argv) {
  tessera_context_v1 ctx = {.header = make_header(sizeof(ctx))};
  tessera_api_info_v1 api = {.header = make_header(sizeof(api))};
  if (tessera_api_query_v1(1, 2, &api, &ctx) != TESSERA_OK)
    return fail_ctx("API 1.2 unavailable", &ctx);
  printf("api %u.%u\n", (unsigned)api.major, (unsigned)api.minor);

  const char *out_path = argc >= 3 ? argv[2] : "hola_sesion.ppm";
  const char *backend = "synthetic.complete";
  uint32_t ports = 1, controls = 8, sys_override = TESSERA_SYSTEM_NONE;
  uint8_t *content = NULL, *memory = NULL, *config = NULL;
  size_t content_len = 0, memory_len = 0;

  if (argc >= 2) {
    content = read_rom(argv[1], &content_len);
    if (!content) {
      fprintf(stderr, "Failed to read ROM: %s\n", argv[1]);
      return 1;
    }
    tessera_detection_v1 det = {.header = make_header(sizeof(det))};
    tessera_candidate_v1 cands[4] = {{0}};
    uint32_t cand_req = 0;
    tessera_status dst = tessera_detect_v1(
        (tessera_bytes_v1){content, content_len}, TESSERA_SYSTEM_NONE, &det,
        cands, 4, &cand_req, &ctx);
    if (dst != TESSERA_OK || det.outcome != 1 ||
        det.system != TESSERA_SYSTEM_MEGA_DRIVE) {
      fprintf(stderr, "Unsupported ROM (status=%d system=%u)\n", (int)dst,
              (unsigned)det.system);
      free(content);
      return 1;
    }
    backend = "megadrive";
    ports = 2;
    controls = 12;
    sys_override = TESSERA_SYSTEM_MEGA_DRIVE;
    memory_len = 65536;
    memory = (uint8_t *)calloc(memory_len, 1);
  } else {
    static const uint8_t fx01_hdr[24] = {
        'T', 'S', 'S', 'Y', 'N', '0', '0', '1', 2, 0, 0, 0,
        7,   0,   0,   0,   0,   0,   0,   0,   0, 0, 0, 0};
    content_len = sizeof(fx01_hdr);
    content = (uint8_t *)malloc(content_len);
    memory_len = 16;
    memory = (uint8_t *)malloc(memory_len);
    if (content)
      memcpy(content, fx01_hdr, content_len);
    if (memory) {
      for (size_t j = 0; j < memory_len; ++j)
        memory[j] = (uint8_t)((3 + 17 * j) % 256);
    }
  }
  if (!content || !memory || !has_backend(backend, &ctx)) {
    fprintf(stderr, "Backend unavailable or allocation failed: %s\n", backend);
    free(content);
    free(memory);
    return 1;
  }

  tessera_session_config_info_v1 cfg_in = {
      .header = make_header(sizeof(cfg_in)),
      .backend_id = {(const uint8_t *)backend, strlen(backend)},
      .initial_persistent_memory = {memory, memory_len},
  };
  uint64_t cfg_req = 0;
  if (tessera_session_config_build_v1(&cfg_in, (tessera_buffer_v1){NULL, 0},
                                      &cfg_req, &ctx) !=
          TESSERA_BUFFER_TOO_SMALL ||
      !(config = (uint8_t *)malloc((size_t)cfg_req)) ||
      tessera_session_config_build_v1(
          &cfg_in, (tessera_buffer_v1){config, cfg_req}, &cfg_req, &ctx) !=
          TESSERA_OK) {
    free(content);
    free(memory);
    free(config);
    return fail_ctx("Config build failed", &ctx);
  }

  tessera_session_create_info_v1 cr = {
      .header = make_header(sizeof(cr)),
      .backend_id = {(const uint8_t *)backend, strlen(backend)},
      .content = {content, content_len},
      .config = {config, cfg_req},
      .initial_persistent_memory = {memory, memory_len},
      .system_override = sys_override,
  };
  tessera_session session = 0;
  if (tessera_session_create_v1(&cr, &session, &ctx) != TESSERA_OK) {
    free(content);
    free(memory);
    free(config);
    return fail_ctx("Session create failed", &ctx);
  }

  tessera_session_info_v1 sinfo = {.header = make_header(sizeof(sinfo))};
  int rc = tessera_session_query_v1(session, &sinfo, &ctx) != TESSERA_OK ? 1 : 0;
  tessera_input_assignment_v1 assigns[24] = {{0}};
  for (uint32_t i = 0; i < ports * controls; ++i) {
    assigns[i].port = i / controls;
    assigns[i].control = i % controls;
  }
  for (uint64_t f = 1; rc == 0 && f <= 300; ++f) {
    assigns[7].value = (f >= 120 && f <= 124) ? 1 : 0;
    tessera_input_frame_v1 in = {.header = make_header(sizeof(in)),
                                 .epoch = sinfo.frame_id.epoch,
                                 .frame = f,
                                 .assignments = assigns,
                                 .count = ports * controls};
    if (tessera_session_step_v1(session, &in, &ctx) != TESSERA_OK)
      rc = fail_ctx("Step failed", &ctx);
  }
  tessera_original_frame_v1 frame = {.header = make_header(sizeof(frame))};
  if (rc == 0 &&
      tessera_original_frame_query_v1(session, &frame, &ctx) != TESSERA_OK)
    rc = fail_ctx("Original frame query failed", &ctx);
  if (rc == 0 && !write_ppm(out_path, &frame)) {
    fprintf(stderr, "Failed to write PPM: %s\n", out_path);
    rc = 1;
  }
  if (rc == 0)
    printf("backend=%s frame=%ux%u out=%s\n", backend, (unsigned)frame.width,
           (unsigned)frame.height, out_path);

  (void)tessera_session_close_v1(session, &ctx);
  free(content);
  free(memory);
  free(config);
  return rc;
}
