/*
 * WP-FIX-16: a launch and a load with a damaged persistent.sfs: empty, cut off anywhere, or full of zeros (what a power cut leaves). KSP throws a
 * NullReferenceException then, which Unity logs; here the call has to say no, and the same process has to fly the undamaged save afterwards.
 *
 *   capi_damaged_save <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 */
#include "capi_followups_common.h"

#define FOLDER "damaged"

static char* whole;
static size_t whole_size;

static const char* path_of(const char* file) {
    static char path[1024];
    snprintf(path, sizeof path, "%s/%s/%s.sfs", saves_dir, FOLDER, file);
    return path;
}

static void read_whole(void) {
    FILE* f = fopen(path_of("persistent"), "rb");
    long n;
    CHECK(f != NULL);
    CHECK(fseek(f, 0, SEEK_END) == 0);
    n = ftell(f);
    CHECK(n > 2000);
    rewind(f);
    free(whole);
    whole = (char*)malloc((size_t)n);
    CHECK(whole != NULL);
    whole_size = fread(whole, 1, (size_t)n, f);
    CHECK(whole_size == (size_t)n);
    fclose(f);
}

/* the first `keep` bytes of the save, then `zeros` zero bytes */
static void write_damaged(size_t keep, size_t zeros) {
    FILE* f = fopen(path_of("persistent"), "wb");
    CHECK(f != NULL);
    CHECK(fwrite(whole, 1, keep, f) == keep);
    while (zeros-- > 0) CHECK(fputc(0, f) == 0);
    CHECK(fclose(f) == 0);
}

/* a new game and a launch; the save the flight scene reads is damaged first. The answer of the scene start */
static int launch(const char* craft, size_t keep, size_t zeros, int damage) {
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, FOLDER) == 1);
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    frames(1);
    if (damage) write_damaged(keep, zeros);
    return kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT);
}

int main(int argc, char** argv) {
    uint64_t hash;
    size_t cut[20], zeros[20];
    int n = 0, i, refused = 0;
    if (argc > 5) {
        /* another name than "saves" would be ignored: it is refused */
        kspcore_game_config cfg;
        char other[1024];
        snprintf(other, sizeof other, "%s_other", argv[4]);
        memset(&cfg, 0, sizeof cfg);
        cfg.struct_size = sizeof cfg;
        cfg.game_root = argv[1];
        cfg.data_dir = argv[2];
        cfg.reduced_model_dir = argv[3];
        cfg.saves_dir = other;
        CHECK(kspcore_game_init(&cfg) == 0);
        CHECK(strstr(kspcore_last_error(), "saves_dir") != NULL);
    }
    start_game(argc, argv, FOLDER);
    CHECK(launch(argv[5], 0, 0, 0) == 1);
    frames(10);
    hash = kspcore_snapshot_hash(kspcore_snapshot(sim));
    /* the save as the launch leaves it, without the flight */
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, FOLDER) == 1);
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    read_whole();
    for (i = 0; i <= 12; ++i, ++n) {
        cut[n] = whole_size * (size_t)i / 13;
        zeros[n] = 0;
    }
    cut[n] = 0, zeros[n++] = whole_size;
    cut[n] = whole_size / 2, zeros[n++] = whole_size - whole_size / 2;
    for (i = 0; i < n; ++i) {
        const int flew = launch(argv[5], cut[i], zeros[i], 1);
        printf("%5u bytes and %5u zeros of %u: launch %s", (unsigned)cut[i], (unsigned)zeros[i], (unsigned)whole_size, flew ? "flies" : "refused");
        if (!flew) {
            const char* why = kspcore_last_error();
            CHECK(why != NULL && why[0] != '\0');
            printf(" (%s)", why);
            ++refused;
        } else {
            frames(10);
        }
        write_damaged(cut[i], zeros[i]);
        printf("; load %s", kspcore_game_load(sim, FOLDER, "persistent") ? "accepted" : "refused");
        /* the ways that read the file with no flight running: each answers, whatever the file holds */
        printf("; fly %s", kspcore_game_fly_vessel(sim, FOLDER, "persistent", -1) ? "accepted" : "refused");
        write_damaged(cut[i], zeros[i]);
        printf("; resume %s\n", kspcore_game_resume_flight(sim, FOLDER, "persistent") ? "accepted" : "refused");
    }
    CHECK(refused > 0);
    CHECK(launch(argv[5], 0, 0, 0) == 1);
    frames(10);
    CHECK(kspcore_snapshot_hash(kspcore_snapshot(sim)) == hash);
    free(whole);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.damaged_save: ok, %d of %d launches refused\n", refused, n);
    return 0;
}
