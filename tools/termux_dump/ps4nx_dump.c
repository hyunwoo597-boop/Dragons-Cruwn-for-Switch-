/* PS4NX dump for Termux (Android) or any Linux: a PS4 fPKG's file list, with every CPK's entries, and the CPK entries
 * whose names look like button pictures, so a game's controller prompts can be made for Switch.
 *
 *   ./ps4nx_dump game.pkg [update.pkg] [out_folder]
 *
 * Writes out_folder/game_files.txt and out_folder/prompt_dump/ (default out_folder: ./<TITLE_ID>). */
#include "gamesrc.h"
#include "cpkx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static int name_has(const char *s, const char *word) {
    for (size_t n = strlen(word); *s; ++s) if (!strncasecmp(s, word, n)) return 1;
    return 0;
}
static int ends_pkg(const char *s) { size_t n = strlen(s); return n > 4 && !strcasecmp(s + n - 4, ".pkg"); }

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "사용법: %s 게임.pkg [업데이트.pkg] [저장할_폴더]\n", argv[0]);
        return 2;
    }
    const char *base = argv[1], *update = NULL, *outdir = NULL;
    if (argc > 2) { if (ends_pkg(argv[2])) { update = argv[2]; if (argc > 3) outdir = argv[3]; } else outdir = argv[2]; }
    px_game g; memset(&g, 0, sizeof g);
    char err[256] = "";
    printf("PKG 여는 중: %s%s%s\n", base, update ? " + " : "", update ? update : "");
    if (px_game_open_pkg(&g, base, update, err, sizeof err)) { fprintf(stderr, "PKG를 열지 못했어요: %s\n", err); return 1; }
    printf("%s | %s | 파일 %d개\n", g.title, g.title_id, g.file_count);
    char dir[512], path[640], dump[640];
    snprintf(dir, sizeof dir, "%s", outdir ? outdir : g.title_id);
    mkdir(dir, 0777);
    snprintf(path, sizeof path, "%s/game_files.txt", dir);
    snprintf(dump, sizeof dump, "%s/prompt_dump", dir);
    mkdir(dump, 0777);
    FILE *out = fopen(path, "w");
    if (!out) { fprintf(stderr, "%s 를 만들지 못했어요\n", path); return 1; }
    static const char *words[] = {"button", "btn", "pad", "key", "icon", "guide", "help", "operation", "ctrl", "control"};
    unsigned long long dumped = 0; int dumped_files = 0;
    for (int i = 0; i < g.file_count; ++i) {
        const px_gfile *f = &g.files[i];
        fprintf(out, "%s\t%llu\n", f->rel, (unsigned long long)f->size);
        size_t n = strlen(f->rel);
        if (n < 4 || strcasecmp(f->rel + n - 4, ".cpk")) continue;
        printf("CPK 읽는 중: %s\n", f->rel);
        px_cpk c;
        if (px_cpk_open(&c, &g, f, err, sizeof err)) { fprintf(out, "  ! %s\n", err); continue; }
        for (int k = 0; k < c.count; ++k) {
            const px_cpk_entry *e = &c.entries[k];
            fprintf(out, "  %s\t%llu\t%llu\n", e->path, (unsigned long long)e->size, (unsigned long long)e->extract_size);
            int match = 0;
            for (size_t w = 0; w < sizeof words / sizeof words[0]; ++w) match |= name_has(e->path, words[w]);
            if (!match || e->extract_size > (8u << 20) || dumped + e->extract_size > (96u << 20)) continue;
            size_t sz = 0; uint8_t *data = px_cpk_read(&c, e, &sz);
            if (!data) continue;
            char name[1400], *q;
            snprintf(name, sizeof name, "%s/%s__%s", dump, f->rel, e->path);
            for (q = name + strlen(dump) + 1; *q; ++q) if (*q == '/' || *q == '\\' || *q == ':') *q = '_';
            FILE *o = fopen(name, "wb");
            if (o) { if (fwrite(data, 1, sz, o) == sz) { dumped += sz; ++dumped_files; } fclose(o); }
            free(data);
        }
        px_cpk_close(&c);
    }
    fclose(out);
    px_game_close(&g);
    printf("\n완료!\n  파일 목록: %s\n  버튼 후보 %d개 (%llu 바이트): %s\n", path, dumped_files, dumped, dump);
    return 0;
}
