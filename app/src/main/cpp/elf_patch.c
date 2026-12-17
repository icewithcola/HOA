#define _GNU_SOURCE
#include <android/log.h>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_NEEDED 32
#define MAX_SONAME 256
#define MAX_RECURSION_DEPTH 32
#define MAX_VISITED_LIBS 64

/*
 * Bounds-checked ELF64 dynamic section & .dynstr locator.
 * Returns 0 on success, -1 on any malformed/truncated header.
 */
static int elf_locate_dynamic_and_strtab(void *map,
                                         size_t file_size,
                                         Elf64_Dyn **out_dyn,
                                         size_t *out_dyn_count,
                                         char **out_dynstr,
                                         size_t *out_strsz)
{
    if (map == NULL || file_size < sizeof(Elf64_Ehdr)) return -1;

    Elf64_Ehdr *ehdr = (Elf64_Ehdr *)map;
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) return -1;
    if (ehdr->e_ident[EI_CLASS] != ELFCLASS64) return -1;
    if (ehdr->e_phoff == 0 || ehdr->e_phnum == 0 ||
        ehdr->e_phentsize != sizeof(Elf64_Phdr)) {
        return -1;
    }
    if ((size_t)ehdr->e_phoff > file_size ||
        (size_t)ehdr->e_phnum > (file_size - (size_t)ehdr->e_phoff) / sizeof(Elf64_Phdr)) {
        return -1;
    }

    Elf64_Phdr *phdr = (Elf64_Phdr *)((char *)map + ehdr->e_phoff);
    Elf64_Off dyn_offset = 0;
    Elf64_Xword dyn_filesz = 0;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            dyn_offset = phdr[i].p_offset;
            dyn_filesz = phdr[i].p_filesz;
            break;
        }
    }
    if (dyn_offset == 0 || dyn_filesz < sizeof(Elf64_Dyn)) return -1;
    if ((size_t)dyn_offset > file_size ||
        (size_t)dyn_filesz > file_size - (size_t)dyn_offset) {
        return -1;
    }

    Elf64_Dyn *dyn = (Elf64_Dyn *)((char *)map + dyn_offset);
    size_t dyn_count = (size_t)dyn_filesz / sizeof(Elf64_Dyn);

    Elf64_Addr strtab_va = 0;
    Elf64_Xword strsz = 0;
    for (size_t i = 0; i < dyn_count && dyn[i].d_tag != DT_NULL; i++) {
        if (dyn[i].d_tag == DT_STRTAB) {
            strtab_va = dyn[i].d_un.d_val;
        } else if (dyn[i].d_tag == DT_STRSZ) {
            strsz = dyn[i].d_un.d_val;
        }
    }
    if (strtab_va == 0) return -1;

    char *dynstr = NULL;
    size_t resolved_strsz = 0;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type != PT_LOAD) continue;
        if (phdr[i].p_offset > (Elf64_Off)file_size ||
            phdr[i].p_filesz > (Elf64_Xword)(file_size - (size_t)phdr[i].p_offset)) {
            continue;
        }
        Elf64_Addr seg_start = phdr[i].p_vaddr;
        Elf64_Addr seg_end = seg_start + phdr[i].p_filesz;
        if (seg_end < seg_start) continue;
        if (strtab_va >= seg_start && strtab_va < seg_end) {
            size_t avail = (size_t)(seg_end - strtab_va);
            if (strsz > 0) {
                if ((size_t)strsz > avail) return -1;
                resolved_strsz = (size_t)strsz;
            } else {
                resolved_strsz = avail;
            }
            dynstr = (char *)map + phdr[i].p_offset + (strtab_va - seg_start);
            break;
        }
    }
    if (dynstr == NULL || resolved_strsz == 0) return -1;

    *out_dyn = dyn;
    *out_dyn_count = dyn_count;
    *out_dynstr = dynstr;
    *out_strsz = resolved_strsz;
    return 0;
}

static char *elf_dynstr_at(char *dynstr, size_t strsz, Elf64_Xword off, size_t *out_len)
{
    if (off >= strsz) return NULL;
    size_t max_len = strsz - (size_t)off;
    char *s = dynstr + off;
    size_t len = strnlen(s, max_len);
    if (len >= max_len) return NULL;
    if (out_len != NULL) *out_len = len;
    return s;
}

// elf_patch_libc_to_libb(path)
//
// In-place replacement: "libc.so\0" -> "libb.so\0" in the ELF .dynstr
// section.  Both strings are exactly 8 bytes, so this is a single
// memcpy — no section growth, no .dynamic shifting.
//
// Returns 0 on success (or if already patched), -1 if the file does not
// have a DT_NEEDED for "libc.so", or on ELF parse errors.

int elf_patch_libc_to_libb(const char *path)
{
    int fd = open(path, O_RDWR);
    if (fd < 0) return -1;

    struct stat st;
    if (fstat(fd, &st) < 0 || st.st_size < (off_t)sizeof(Elf64_Ehdr)) {
        close(fd);
        return -1;
    }

    void *map = mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return -1;

    Elf64_Dyn *dyn = NULL;
    size_t dyn_count = 0;
    char *dynstr = NULL;
    size_t strsz = 0;
    if (elf_locate_dynamic_and_strtab(map, (size_t)st.st_size,
                                      &dyn, &dyn_count, &dynstr, &strsz) != 0) {
        munmap(map, (size_t)st.st_size);
        return -1;
    }

    // Check if "libb.so" already present (already patched)
    for (size_t i = 0; i < dyn_count && dyn[i].d_tag != DT_NULL; i++) {
        if (dyn[i].d_tag == DT_NEEDED) {
            char *name = elf_dynstr_at(dynstr, strsz, dyn[i].d_un.d_val, NULL);
            if (name != NULL && strcmp(name, "libb.so") == 0) {
                munmap(map, (size_t)st.st_size);
                return 0;
            }
        }
    }

    // Find DT_NEEDED for "libc.so" and replace in-place
    int patched = 0;
    for (size_t i = 0; i < dyn_count && dyn[i].d_tag != DT_NULL; i++) {
        if (dyn[i].d_tag == DT_NEEDED) {
            char *name = elf_dynstr_at(dynstr, strsz, dyn[i].d_un.d_val, NULL);
            if (name != NULL && strcmp(name, "libc.so") == 0) {
                memcpy(name, "libb.so", 8);
                patched = 1;
                break;
            }
        }
    }

    munmap(map, (size_t)st.st_size);
    return patched ? 0 : -1;
}

// elf_patch_runpath_to_origin(path)
//
// Overwrite DT_RUNPATH (and DT_RPATH if present) with "$ORIGIN" so that
// the linker resolves DT_NEEDED dependencies from the same directory as
// the loading .so, rather than the OHOS build-machine path baked in by
// the HarmonyOS toolchain.
//
// Returns 0 on success (patched or already "$ORIGIN"), -1 if none present or error.

int elf_patch_runpath_to_origin(const char *path)
{
    int fd = open(path, O_RDWR);
    if (fd < 0) return -1;

    struct stat st;
    if (fstat(fd, &st) < 0 || st.st_size < (off_t)sizeof(Elf64_Ehdr)) {
        close(fd);
        return -1;
    }

    void *map = mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return -1;

    Elf64_Dyn *dyn = NULL;
    size_t dyn_count = 0;
    char *dynstr = NULL;
    size_t strsz = 0;
    if (elf_locate_dynamic_and_strtab(map, (size_t)st.st_size,
                                      &dyn, &dyn_count, &dynstr, &strsz) != 0) {
        munmap(map, (size_t)st.st_size);
        return -1;
    }

    int patched = 0;
    for (size_t i = 0; i < dyn_count && dyn[i].d_tag != DT_NULL; i++) {
        if (dyn[i].d_tag == DT_RUNPATH || dyn[i].d_tag == DT_RPATH) {
            size_t len = 0;
            char *val = elf_dynstr_at(dynstr, strsz, dyn[i].d_un.d_val, &len);
            if (val == NULL) continue;
            if (strcmp(val, "$ORIGIN") == 0) {
                patched = 1;
            } else if (len >= 7) {
                memcpy(val, "$ORIGIN", 8);
                patched = 1;
            }
        }
    }

    munmap(map, (size_t)st.st_size);
    return patched ? 0 : -1;
}

// Read DT_NEEDED sonames from an ELF shared library.
// needed: array of at least max elements, each char[MAX_SONAME].
// Returns number of DT_NEEDED entries, or -1 on error.
int elf_read_needed(const char *path, char (*needed)[MAX_SONAME], int max)
{
    if (path == NULL || needed == NULL || max <= 0) return -1;

    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;

    struct stat st;
    if (fstat(fd, &st) < 0 || st.st_size < (off_t)sizeof(Elf64_Ehdr)) {
        close(fd);
        return -1;
    }

    void *map = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return -1;

    Elf64_Dyn *dyn = NULL;
    size_t dyn_count = 0;
    char *dynstr = NULL;
    size_t strsz = 0;
    if (elf_locate_dynamic_and_strtab(map, (size_t)st.st_size,
                                      &dyn, &dyn_count, &dynstr, &strsz) != 0) {
        munmap(map, (size_t)st.st_size);
        return -1;
    }

    int count = 0;
    for (size_t i = 0; i < dyn_count && dyn[i].d_tag != DT_NULL && count < max; i++) {
        if (dyn[i].d_tag == DT_NEEDED) {
            char *name = elf_dynstr_at(dynstr, strsz, dyn[i].d_un.d_val, NULL);
            if (name != NULL) {
                strncpy(needed[count], name, MAX_SONAME - 1);
                needed[count][MAX_SONAME - 1] = '\0';
                count++;
            }
        }
    }

    munmap(map, (size_t)st.st_size);
    return count;
}

static void format_needed_list(char (*needed)[MAX_SONAME], int n,
                               char *out, size_t out_sz)
{
    if (out == NULL || out_sz == 0) return;
    out[0] = '\0';
    size_t pos = 0;
    for (int i = 0; i < n; i++) {
        int written = snprintf(out + pos, out_sz - pos, "%s%s",
                               (i > 0) ? "," : "", needed[i]);
        if (written < 0) break;
        if ((size_t)written >= out_sz - pos) {
            pos = out_sz - 1;
            break;
        }
        pos += (size_t)written;
    }
}

struct load_visit_ctx {
    char visited[MAX_VISITED_LIBS][MAX_SONAME];
    int count;
};

static int ctx_has_visited(const struct load_visit_ctx *ctx, const char *name)
{
    for (int i = 0; i < ctx->count; i++) {
        if (strcmp(ctx->visited[i], name) == 0) return 1;
    }
    return 0;
}

static void ctx_mark_visited(struct load_visit_ctx *ctx, const char *name)
{
    if (ctx->count >= MAX_VISITED_LIBS) return;
    strncpy(ctx->visited[ctx->count], name, MAX_SONAME - 1);
    ctx->visited[ctx->count][MAX_SONAME - 1] = '\0';
    ctx->count++;
}

static int elf_load_with_deps_rec(const char *path,
                                  int depth,
                                  struct load_visit_ctx *ctx,
                                  char *err_buf, size_t err_buf_sz,
                                  char *needed_buf, size_t needed_buf_sz)
{
    void *check = dlopen(path, RTLD_NOW | RTLD_NOLOAD);
    if (check != NULL) {
        dlclose(check);
        return 0;
    }

    const char *slash = strrchr(path, '/');
    const char *basename = slash ? slash + 1 : path;
    if (depth > MAX_RECURSION_DEPTH || ctx_has_visited(ctx, basename)) {
        return 0;
    }
    ctx_mark_visited(ctx, basename);

    char needed[MAX_NEEDED][MAX_SONAME];
    int n = elf_read_needed(path, needed, MAX_NEEDED);
    if (depth == 0 && needed_buf != NULL && needed_buf_sz > 0) {
        if (n > 0) {
            format_needed_list(needed, n, needed_buf, needed_buf_sz);
        } else {
            needed_buf[0] = '\0';
        }
    }

    char dir[4096];
    if (slash) {
        size_t len = (size_t)(slash - path);
        if (len >= sizeof(dir)) len = sizeof(dir) - 1;
        memcpy(dir, path, len);
        dir[len] = '\0';
    } else {
        dir[0] = '.';
        dir[1] = '\0';
    }

    char failed_dep[MAX_SONAME];
    failed_dep[0] = '\0';
    if (n > 0) {
        for (int i = 0; i < n; i++) {
            char dep_path[4096];
            snprintf(dep_path, sizeof(dep_path), "%s/%s", dir, needed[i]);
            if (access(dep_path, F_OK) == 0) {
                if (elf_load_with_deps_rec(dep_path, depth + 1, ctx,
                                           NULL, 0, NULL, 0) != 0 &&
                    failed_dep[0] == '\0') {
                    strncpy(failed_dep, needed[i], sizeof(failed_dep) - 1);
                    failed_dep[sizeof(failed_dep) - 1] = '\0';
                }
            }
        }
    }

    // Clear stale dlerror before dlopen
    (void)dlerror();
    void *handle = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
    if (handle == NULL) {
        const char *dlerr = dlerror();
        const char *reason = (dlerr != NULL && dlerr[0] != '\0') ? dlerr : "unknown dlopen error";
        char local_needed[512];
        if (n > 0) {
            format_needed_list(needed, n, local_needed, sizeof(local_needed));
        } else {
            local_needed[0] = '\0';
        }

        if (err_buf != NULL && err_buf_sz > 0) {
            if (failed_dep[0] != '\0') {
                snprintf(err_buf, err_buf_sz, "%s (failed local dep: %s)", reason, failed_dep);
            } else {
                snprintf(err_buf, err_buf_sz, "%s", reason);
            }
        }
        __android_log_print(ANDROID_LOG_WARN, "BRIDGE-LOAD",
                            "dlopen(%s) FAILED: %s%s%s%s | DT_NEEDED=[%s]",
                            path,
                            reason,
                            failed_dep[0] ? " (failed local dep: " : "",
                            failed_dep[0] ? failed_dep : "",
                            failed_dep[0] ? ")" : "",
                            local_needed);
        return -1;
    }
    __android_log_print(ANDROID_LOG_INFO, "BRIDGE-LOAD",
                        "dlopen(%s) OK", path);
    return 0;
}

// Direct load: a single dlopen(RTLD_NOW | RTLD_GLOBAL) with no NOLOAD probe and
// no DT_NEEDED re-parse.  Intended for cached topological-order loading
// (ElfPatchCache warm path), where dependencies are already loaded in order.
// Returns 0 on success, -1 on failure (err_buf receives dlerror()).
int elf_load_direct_ex(const char *path, char *err_buf, size_t err_buf_sz)
{
    if (err_buf != NULL && err_buf_sz > 0) err_buf[0] = '\0';
    if (path == NULL || path[0] == '\0') {
        if (err_buf != NULL && err_buf_sz > 0)
            snprintf(err_buf, err_buf_sz, "empty library path");
        return -1;
    }
    void *handle = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
    if (handle == NULL) {
        const char *e = dlerror();
        if (err_buf != NULL && err_buf_sz > 0)
            snprintf(err_buf, err_buf_sz, "%s", e ? e : "dlopen failed");
        return -1;
    }
    return 0;
}

int elf_load_with_deps_ex(const char *path,
                          char *err_buf, size_t err_buf_sz,
                          char *needed_buf, size_t needed_buf_sz)
{
    if (err_buf != NULL && err_buf_sz > 0) err_buf[0] = '\0';
    if (needed_buf != NULL && needed_buf_sz > 0) needed_buf[0] = '\0';
    if (path == NULL || path[0] == '\0') {
        if (err_buf != NULL && err_buf_sz > 0) {
            snprintf(err_buf, err_buf_sz, "empty library path");
        }
        return -1;
    }

    struct load_visit_ctx ctx;
    ctx.count = 0;
    return elf_load_with_deps_rec(path, 0, &ctx, err_buf, err_buf_sz,
                                  needed_buf, needed_buf_sz);
}

// Load a shared library, recursively loading its DT_NEEDED dependencies
// found in the same directory first.  Uses RTLD_NOLOAD to skip already-
// loaded libraries and a visited guard to avoid infinite recursion on
// circular deps.
// Returns 0 on success, -1 on failure.
int elf_load_with_deps(const char *path)
{
    char err_buf[512];
    char needed_buf[512];
    return elf_load_with_deps_ex(path, err_buf, sizeof(err_buf),
                                 needed_buf, sizeof(needed_buf));
}

/*
 * Patch DT_SONAME and DT_NEEDED entries matching "libc++_shared.so" (15 chars)
 * to "libcpp_n1_oh.so" (15 chars) in-place so that a HAP's OHOS libc++_shared.so
 * (std::__n1) can be loaded alongside Android NDK's libc++_shared.so (std::__ndk1)
 * without colliding on SONAME in clns-9.
 *
 * Returns 0 if patched or already patched, -1 if not found or on error.
 */
int elf_patch_libcxx(const char *path)
{
    int fd = open(path, O_RDWR);
    if (fd < 0) return -1;

    struct stat st;
    if (fstat(fd, &st) < 0 || st.st_size < (off_t)sizeof(Elf64_Ehdr)) {
        close(fd);
        return -1;
    }

    void *map = mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return -1;

    Elf64_Dyn *dyn = NULL;
    size_t dyn_count = 0;
    char *dynstr = NULL;
    size_t strsz = 0;
    if (elf_locate_dynamic_and_strtab(map, (size_t)st.st_size,
                                      &dyn, &dyn_count, &dynstr, &strsz) != 0) {
        munmap(map, (size_t)st.st_size);
        return -1;
    }

    int found = 0;
    for (size_t i = 0; i < dyn_count && dyn[i].d_tag != DT_NULL; i++) {
        if (dyn[i].d_tag == DT_NEEDED || dyn[i].d_tag == DT_SONAME) {
            char *name = elf_dynstr_at(dynstr, strsz, dyn[i].d_un.d_val, NULL);
            if (name == NULL) continue;
            if (strcmp(name, "libc++_shared.so") == 0) {
                memcpy(name, "libcpp_n1_oh.so", 16);
                found = 1;
            } else if (strcmp(name, "libcpp_n1_oh.so") == 0) {
                found = 1;
            }
        }
    }

    munmap(map, (size_t)st.st_size);
    return found ? 0 : -1;
}

/*
 * Rewrite undefined ("UND") dynamic symbol references for signal functions
 * ("sigaction", "sigprocmask", "signal") in .dynstr to exact-length aliases
 * ("hoa_sigac", "hoa_sigmask", "hoa_sg") exported by libb.so.
 *
 * This runs on disk before dlopen() so that constructors (.init / .init_array)
 * resolve directly to libb.so's musl ABI bridge instead of app_process64's
 * libsigchain.so / bionic libc.so (which expect bionic's struct sigaction).
 *
 * Returns number of symbols patched (>= 0), or -1 on error.
 */
int elf_patch_signals(const char *path)
{
    int fd = open(path, O_RDWR);
    if (fd < 0) return -1;

    struct stat st;
    if (fstat(fd, &st) < 0) { close(fd); return -1; }
    if (st.st_size < (off_t)sizeof(Elf64_Ehdr)) { close(fd); return -1; }

    void *map = mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return -1;

    Elf64_Ehdr *ehdr = (Elf64_Ehdr *)map;
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) goto fail4;
    if (ehdr->e_ident[EI_CLASS] != ELFCLASS64) goto fail4;
    if (ehdr->e_phoff == 0 || ehdr->e_phnum == 0 ||
        ehdr->e_phentsize != sizeof(Elf64_Phdr) ||
        (size_t)ehdr->e_phoff > (size_t)st.st_size ||
        (size_t)ehdr->e_phnum > ((size_t)st.st_size - (size_t)ehdr->e_phoff) / sizeof(Elf64_Phdr)) {
        goto fail4;
    }

    Elf64_Phdr *phdr = (Elf64_Phdr *)((char *)map + ehdr->e_phoff);
    Elf64_Off dyn_offset = 0;
    Elf64_Xword dyn_filesz = 0;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            dyn_offset = phdr[i].p_offset;
            dyn_filesz = phdr[i].p_filesz;
            break;
        }
    }
    if (dyn_offset == 0 || dyn_filesz < sizeof(Elf64_Dyn) ||
        (size_t)dyn_offset > (size_t)st.st_size ||
        (size_t)dyn_filesz > (size_t)st.st_size - (size_t)dyn_offset) {
        goto fail4;
    }

    Elf64_Dyn *dyn = (Elf64_Dyn *)((char *)map + dyn_offset);
    size_t dyn_count = (size_t)dyn_filesz / sizeof(Elf64_Dyn);
    Elf64_Addr strtab_va = 0, symtab_va = 0, hash_va = 0;
    Elf64_Xword strsz = 0;
    for (size_t i = 0; i < dyn_count && dyn[i].d_tag != DT_NULL; i++) {
        if (dyn[i].d_tag == DT_STRTAB) strtab_va = dyn[i].d_un.d_val;
        else if (dyn[i].d_tag == DT_STRSZ) strsz = dyn[i].d_un.d_val;
        else if (dyn[i].d_tag == DT_SYMTAB) symtab_va = dyn[i].d_un.d_val;
        else if (dyn[i].d_tag == DT_HASH) hash_va = dyn[i].d_un.d_val;
    }
    if (strtab_va == 0 || strsz == 0 || symtab_va == 0) goto fail4;

    char *dynstr = NULL;
    const Elf64_Sym *dynsym = NULL;
    size_t symtab_max_bytes = 0;
    const uint32_t *sysv_hash = NULL;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type != PT_LOAD) continue;
        Elf64_Addr seg_start = phdr[i].p_vaddr;
        Elf64_Addr seg_end = seg_start + phdr[i].p_filesz;
        if (seg_end < seg_start) continue;
        if (phdr[i].p_offset > (Elf64_Off)st.st_size ||
            phdr[i].p_filesz > (Elf64_Xword)((size_t)st.st_size - (size_t)phdr[i].p_offset)) continue;

        if (strtab_va >= seg_start && strtab_va < seg_end && strsz <= seg_end - strtab_va) {
            dynstr = (char *)map + phdr[i].p_offset + (strtab_va - seg_start);
        }
        if (symtab_va >= seg_start && symtab_va < seg_end) {
            dynsym = (const Elf64_Sym *)((char *)map + phdr[i].p_offset + (symtab_va - seg_start));
            symtab_max_bytes = seg_end - symtab_va;
        }
        if (hash_va != 0 && hash_va >= seg_start && hash_va < seg_end && 8 <= seg_end - hash_va) {
            sysv_hash = (const uint32_t *)((char *)map + phdr[i].p_offset + (hash_va - seg_start));
        }
    }
    if (dynstr == NULL || dynsym == NULL) goto fail4;

    /* Determine symbol count: prefer SHT_DYNSYM, fall back to DT_HASH nchain. */
    size_t nsyms = 0;
    if (ehdr->e_shoff != 0 && ehdr->e_shnum > 0 &&
        ehdr->e_shentsize == sizeof(Elf64_Shdr) &&
        (size_t)ehdr->e_shoff <= (size_t)st.st_size &&
        (size_t)ehdr->e_shnum <= ((size_t)st.st_size - (size_t)ehdr->e_shoff) / sizeof(Elf64_Shdr)) {
        const Elf64_Shdr *shdr = (const Elf64_Shdr *)((char *)map + ehdr->e_shoff);
        for (int i = 0; i < ehdr->e_shnum; i++) {
            if (shdr[i].sh_type == SHT_DYNSYM) {
                if (shdr[i].sh_offset <= (Elf64_Off)st.st_size &&
                    shdr[i].sh_size <= (Elf64_Xword)((size_t)st.st_size - (size_t)shdr[i].sh_offset)) {
                    nsyms = shdr[i].sh_size / sizeof(Elf64_Sym);
                }
                break;
            }
        }
    }
    if (nsyms == 0 && sysv_hash != NULL) {
        nsyms = sysv_hash[1];
    }
    if (nsyms == 0 || nsyms > symtab_max_bytes / sizeof(Elf64_Sym)) {
        goto fail4;
    }

    int patched = 0;
    for (size_t i = 0; i < nsyms; i++) {
        if (dynsym[i].st_shndx != SHN_UNDEF) continue;
        Elf64_Word off = dynsym[i].st_name;
        if (off >= strsz) continue;
        size_t max_len = (size_t)(strsz - off);
        char *name = dynstr + off;
        if (strnlen(name, max_len) >= max_len) continue;

        if (strcmp(name, "sigaction") == 0) {
            memcpy(name, "hoa_sigac", 10);
            patched++;
        } else if (strcmp(name, "sigprocmask") == 0) {
            memcpy(name, "hoa_sigmask", 12);
            patched++;
        } else if (strcmp(name, "signal") == 0) {
            memcpy(name, "hoa_sg", 7);
            patched++;
        }
    }

    munmap(map, (size_t)st.st_size);
    return patched;

fail4:
    munmap(map, (size_t)st.st_size);
    return -1;
}
