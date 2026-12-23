#define _POSIX_C_SOURCE 200809L
/* Harness libFuzzer untuk pemuat/verifier bytecode (.morcb) dan (opsional) eksekusinya.
   Build: clang -g -O1 -fsanitize=fuzzer,address,undefined [-DFUZZ_EXEC] ...   (lihat tests/run_fuzz.sh)
   Bytecode tidak valid harus selalu ditolak dengan aman; bytecode yang lolos verifier boleh gagal saat runtime tetapi tidak boleh crash. */
#include "morc/bytecode.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    char err[256];
    Module *m = module_read(data, size, err, sizeof err);
    if (!m) return 0;
#ifdef FUZZ_EXEC
    setenv("MORC_MAX_RANGE", "1000", 1);
    snprintf(m->profile, sizeof m->profile, "strict"); /* tanpa izin database/filesystem: tidak ada efek samping */
    for (size_t i = 0; i < m->nallow; i++) free(m->allow[i]);
    m->nallow = 0;
    static FILE *devnull;
    if (!devnull) devnull = fopen("/dev/null", "w");
    MorcDiagList dl;
    diag_init(&dl, "fuzz", NULL, 0);
    VmOptions vo = {NULL, 5000};
    (void)vm_run_ex(m, &dl, devnull ? devnull : stdout, &vo);
    diag_free(&dl);
#endif
    module_free(m);
    return 0;
}
