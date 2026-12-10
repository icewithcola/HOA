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

// elf_patch_libc_to_libb(path)
//
// In-place replacement: "libc.so\0" → "libb.so\0" in the ELF .dynstr
// section.  Both strings are exactly 8 bytes, so this is a single
// memcpy — no section growth, no .dynamic shifting.
//
// Returns 0 on success, -1 if the file does not have a DT_NEEDED for
// "libc.so", or on ELF parse errors.

int elf_patch_libc_to_libb(const char *path)
{
    int fd = open(path, O_RDWR);
    if (fd < 0) return -1;

    struct stat st;
    if (fstat(fd, &st) < 0) { close(fd); return -1; }

    void *map = mmap(NULL, st.st_size, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return -1;

    // Validate ELF header
    if (st.st_size < (off_t)sizeof(Elf64_Ehdr)) goto fail;
    Elf64_Ehdr *ehdr = (Elf64_Ehdr *)map;
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) goto fail;
    if (ehdr->e_ident[EI_CLASS] != ELFCLASS64) goto fail;

    // Find PT_DYNAMIC
    Elf64_Phdr *phdr = (Elf64_Phdr *)((char *)map + ehdr->e_phoff);
    Elf64_Addr dyn_addr = 0;
    Elf64_Off dyn_offset = 0;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            dyn_addr = phdr[i].p_vaddr;
            dyn_offset = phdr[i].p_offset;
            break;
        }
    }
    if (dyn_addr == 0) goto fail;

    // Walk .dynamic to find DT_STRTAB
    Elf64_Dyn *dyn = (Elf64_Dyn *)((char *)map + dyn_offset);
    const char *dynstr = NULL;
    for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_STRTAB) {
            // d_un.d_ptr is a virtual address; convert to file offset.
            // For .dynstr this is typically in the first PT_LOAD segment,
            // so vaddr → file offset is: file = vaddr - p_vaddr + p_offset.
            int found = 0;
            for (int i = 0; i < ehdr->e_phnum; i++) {
                if (phdr[i].p_type == PT_LOAD &&
                    d->d_un.d_val >= phdr[i].p_vaddr &&
                    d->d_un.d_val < phdr[i].p_vaddr + phdr[i].p_filesz) {
                    dynstr = (const char *)map + phdr[i].p_offset
                             + (d->d_un.d_val - phdr[i].p_vaddr);
                    found = 1;
                    break;
                }
            }
            if (!found) goto fail;
            break;
        }
    }
    if (dynstr == NULL) goto fail;

    // Check if "libb.so" already present (already patched)
    int already_patched = 0;
    for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_NEEDED &&
            strcmp(dynstr + d->d_un.d_val, "libb.so") == 0) {
            already_patched = 1;
            break;
        }
    }
    if (already_patched) { munmap(map, st.st_size); return 0; }

    // Find DT_NEEDED for "libc.so" and replace in-place
    int patched = 0;
    for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_NEEDED &&
            strcmp(dynstr + d->d_un.d_val, "libc.so") == 0) {
            memcpy((char *)dynstr + d->d_un.d_val, "libb.so", 8);
            patched = 1;
            break;
        }
    }

    munmap(map, st.st_size);
    return patched ? 0 : -1;

fail:
    munmap(map, st.st_size);
    return -1;
}

// elf_patch_runpath_to_origin(path)
//
// Overwrite DT_RUNPATH (and DT_RPATH if present) with "$ORIGIN" so that
// the linker resolves DT_NEEDED dependencies from the same directory as
// the loading .so, rather than the OHOS build-machine path baked in by
// the HarmonyOS toolchain.
//
// "$ORIGIN" is 8 bytes (including NUL).  The existing RUNPATH string is
// always longer (typically a build-machine absolute path), so we can
// overwrite in place without growing any section.
//
// Returns 0 on success (or if no RUNPATH/RPATH present), -1 on error.

int elf_patch_runpath_to_origin(const char *path)
{
    int fd = open(path, O_RDWR);
    if (fd < 0) return -1;

    struct stat st;
    if (fstat(fd, &st) < 0) { close(fd); return -1; }

    void *map = mmap(NULL, st.st_size, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return -1;

    if (st.st_size < (off_t)sizeof(Elf64_Ehdr)) goto fail2;
    Elf64_Ehdr *ehdr = (Elf64_Ehdr *)map;
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) goto fail2;
    if (ehdr->e_ident[EI_CLASS] != ELFCLASS64) goto fail2;

    Elf64_Phdr *phdr = (Elf64_Phdr *)((char *)map + ehdr->e_phoff);
    Elf64_Off dyn_offset = 0;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            dyn_offset = phdr[i].p_offset;
            break;
        }
    }
    if (dyn_offset == 0) goto fail2;

    Elf64_Dyn *dyn = (Elf64_Dyn *)((char *)map + dyn_offset);

    // Find .dynstr
    const char *dynstr = NULL;
    for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_STRTAB) {
            int found = 0;
            for (int i = 0; i < ehdr->e_phnum; i++) {
                if (phdr[i].p_type == PT_LOAD &&
                    d->d_un.d_val >= phdr[i].p_vaddr &&
                    d->d_un.d_val < phdr[i].p_vaddr + phdr[i].p_filesz) {
                    dynstr = (const char *)map + phdr[i].p_offset
                             + (d->d_un.d_val - phdr[i].p_vaddr);
                    found = 1;
                    break;
                }
            }
            if (!found) goto fail2;
            break;
        }
    }
    if (dynstr == NULL) goto fail2;

    int patched = 0;

    for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_RUNPATH) {
            memcpy((char *)dynstr + d->d_un.d_val, "$ORIGIN", 8);
            patched = 1;
        }
        // Also clear DT_RPATH if present, so RUNPATH takes effect
        // even when the executable has an RPATH.
        if (d->d_tag == DT_RPATH) {
            memcpy((char *)dynstr + d->d_un.d_val, "$ORIGIN", 8);
            patched = 1;
        }
    }

    munmap(map, st.st_size);
    return patched ? 0 : -1;

fail2:
    munmap(map, st.st_size);
    return -1;
}

#define MAX_NEEDED 32
#define MAX_SONAME 256

// Read DT_NEEDED sonames from an ELF shared library.
// needed: array of at least max elements, each char[MAX_SONAME].
// Returns number of DT_NEEDED entries, or -1 on error.
int elf_read_needed(const char *path, char (*needed)[MAX_SONAME], int max)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;

    struct stat st;
    if (fstat(fd, &st) < 0) { close(fd); return -1; }

    void *map = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return -1;

    if (st.st_size < (off_t)sizeof(Elf64_Ehdr)) { munmap(map, st.st_size); return -1; }
    Elf64_Ehdr *ehdr = (Elf64_Ehdr *)map;
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) { munmap(map, st.st_size); return -1; }
    if (ehdr->e_ident[EI_CLASS] != ELFCLASS64) { munmap(map, st.st_size); return -1; }

    Elf64_Phdr *phdr = (Elf64_Phdr *)((char *)map + ehdr->e_phoff);
    Elf64_Off dyn_offset = 0;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            dyn_offset = phdr[i].p_offset;
            break;
        }
    }
    if (dyn_offset == 0) { munmap(map, st.st_size); return -1; }

    Elf64_Dyn *dyn = (Elf64_Dyn *)((char *)map + dyn_offset);

    const char *dynstr = NULL;
    for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_STRTAB) {
            for (int i = 0; i < ehdr->e_phnum; i++) {
                if (phdr[i].p_type == PT_LOAD &&
                    d->d_un.d_val >= phdr[i].p_vaddr &&
                    d->d_un.d_val < phdr[i].p_vaddr + phdr[i].p_filesz) {
                    dynstr = (const char *)map + phdr[i].p_offset
                             + (d->d_un.d_val - phdr[i].p_vaddr);
                    break;
                }
            }
            break;
        }
    }

    int count = 0;
    if (dynstr != NULL) {
        for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL && count < max; d++) {
            if (d->d_tag == DT_NEEDED) {
                strncpy(needed[count], dynstr + d->d_un.d_val, MAX_SONAME - 1);
                needed[count][MAX_SONAME - 1] = '\0';
                count++;
            }
        }
    }

    munmap(map, st.st_size);
    return count;
}

// Load a shared library, recursively loading its DT_NEEDED dependencies
// found in the same directory first.  Uses RTLD_NOLOAD to skip already-
// loaded libraries and avoid infinite recursion on circular deps.
// Returns 0 on success, -1 on failure.
int elf_load_with_deps(const char *path)
{
    void *check = dlopen(path, RTLD_NOW | RTLD_NOLOAD);
    if (check != NULL) {
        dlclose(check);
        return 0;
    }

    char needed[MAX_NEEDED][MAX_SONAME];
    int n = elf_read_needed(path, needed, MAX_NEEDED);

    char dir[4096];
    const char *slash = strrchr(path, '/');
    if (slash) {
        size_t len = slash - path;
        memcpy(dir, path, len);
        dir[len] = '\0';
    } else {
        dir[0] = '.';
        dir[1] = '\0';
    }

    if (n > 0) {
        for (int i = 0; i < n; i++) {
            char dep_path[4096];
            snprintf(dep_path, sizeof(dep_path), "%s/%s", dir, needed[i]);
            if (access(dep_path, F_OK) == 0) {
                elf_load_with_deps(dep_path);
            }
        }
    }

    void *handle = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
    if (handle == NULL) {
        __android_log_print(ANDROID_LOG_WARN, "BRIDGE-LOAD",
                            "dlopen(%s): %s", path, dlerror());
        return -1;
    }
    __android_log_print(ANDROID_LOG_INFO, "BRIDGE-LOAD",
                        "dlopen(%s) OK", path);
    return 0;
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
    if (fstat(fd, &st) < 0) { close(fd); return -1; }

    void *map = mmap(NULL, st.st_size, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return -1;

    if (st.st_size < (off_t)sizeof(Elf64_Ehdr)) goto fail3;
    Elf64_Ehdr *ehdr = (Elf64_Ehdr *)map;
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) goto fail3;
    if (ehdr->e_ident[EI_CLASS] != ELFCLASS64) goto fail3;

    Elf64_Phdr *phdr = (Elf64_Phdr *)((char *)map + ehdr->e_phoff);
    Elf64_Off dyn_offset = 0;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            dyn_offset = phdr[i].p_offset;
            break;
        }
    }
    if (dyn_offset == 0) goto fail3;

    Elf64_Dyn *dyn = (Elf64_Dyn *)((char *)map + dyn_offset);
    const char *dynstr = NULL;
    for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_STRTAB) {
            for (int i = 0; i < ehdr->e_phnum; i++) {
                if (phdr[i].p_type == PT_LOAD &&
                    d->d_un.d_val >= phdr[i].p_vaddr &&
                    d->d_un.d_val < phdr[i].p_vaddr + phdr[i].p_filesz) {
                    dynstr = (const char *)map + phdr[i].p_offset
                             + (d->d_un.d_val - phdr[i].p_vaddr);
                    break;
                }
            }
            break;
        }
    }
    if (dynstr == NULL) goto fail3;

    int found = 0;
    for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_NEEDED || d->d_tag == DT_SONAME) {
            const char *name = dynstr + d->d_un.d_val;
            if (strcmp(name, "libc++_shared.so") == 0) {
                memcpy((char *)dynstr + d->d_un.d_val, "libcpp_n1_oh.so", 16);
                found = 1;
            } else if (strcmp(name, "libcpp_n1_oh.so") == 0) {
                found = 1;
            }
        }
    }

    munmap(map, st.st_size);
    return found ? 0 : -1;

fail3:
    munmap(map, st.st_size);
    return -1;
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

    void *map = mmap(NULL, st.st_size, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return -1;

    Elf64_Ehdr *ehdr = (Elf64_Ehdr *)map;
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) goto fail4;
    if (ehdr->e_ident[EI_CLASS] != ELFCLASS64) goto fail4;
    if (ehdr->e_phoff == 0 || ehdr->e_phnum == 0 ||
        ehdr->e_phoff + (size_t)ehdr->e_phnum * sizeof(Elf64_Phdr) > (size_t)st.st_size) {
        goto fail4;
    }

    Elf64_Phdr *phdr = (Elf64_Phdr *)((char *)map + ehdr->e_phoff);
    Elf64_Off dyn_offset = 0;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            dyn_offset = phdr[i].p_offset;
            break;
        }
    }
    if (dyn_offset == 0 || dyn_offset >= (Elf64_Off)st.st_size) goto fail4;

    Elf64_Dyn *dyn = (Elf64_Dyn *)((char *)map + dyn_offset);
    Elf64_Addr strtab_va = 0, symtab_va = 0, hash_va = 0;
    Elf64_Xword strsz = 0;
    for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_STRTAB) strtab_va = d->d_un.d_val;
        else if (d->d_tag == DT_STRSZ) strsz = d->d_un.d_val;
        else if (d->d_tag == DT_SYMTAB) symtab_va = d->d_un.d_val;
        else if (d->d_tag == DT_HASH) hash_va = d->d_un.d_val;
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
        if (phdr[i].p_offset + phdr[i].p_filesz > (Elf64_Xword)st.st_size) continue;

        if (strtab_va >= seg_start && strtab_va + strsz <= seg_end) {
            dynstr = (char *)map + phdr[i].p_offset + (strtab_va - seg_start);
        }
        if (symtab_va >= seg_start && symtab_va < seg_end) {
            dynsym = (const Elf64_Sym *)((char *)map + phdr[i].p_offset + (symtab_va - seg_start));
            symtab_max_bytes = seg_end - symtab_va;
        }
        if (hash_va != 0 && hash_va >= seg_start && hash_va + 8 <= seg_end) {
            sysv_hash = (const uint32_t *)((char *)map + phdr[i].p_offset + (hash_va - seg_start));
        }
    }
    if (dynstr == NULL || dynsym == NULL) goto fail4;

    /* Determine symbol count: prefer SHT_DYNSYM, fall back to DT_HASH nchain. */
    size_t nsyms = 0;
    if (ehdr->e_shoff != 0 && ehdr->e_shnum > 0 &&
        ehdr->e_shentsize == sizeof(Elf64_Shdr) &&
        ehdr->e_shoff + (size_t)ehdr->e_shnum * sizeof(Elf64_Shdr) <= (size_t)st.st_size) {
        const Elf64_Shdr *shdr = (const Elf64_Shdr *)((char *)map + ehdr->e_shoff);
        for (int i = 0; i < ehdr->e_shnum; i++) {
            if (shdr[i].sh_type == SHT_DYNSYM) {
                if (shdr[i].sh_offset + shdr[i].sh_size <= (Elf64_Xword)st.st_size) {
                    nsyms = shdr[i].sh_size / sizeof(Elf64_Sym);
                }
                break;
            }
        }
    }
    if (nsyms == 0 && sysv_hash != NULL) {
        nsyms = sysv_hash[1];
    }
    if (nsyms == 0 || nsyms * sizeof(Elf64_Sym) > symtab_max_bytes) {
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

    munmap(map, st.st_size);
    return patched;

fail4:
    munmap(map, st.st_size);
    return -1;
}
